#include "fat32.h"
#include "ata.h"

#define FAT32_MAX_FAT_COPIES 2u
#define FAT32_EOC 0x0FFFFFF8u
#define FAT32_BAD_CLUSTER 0x0FFFFFF7u
#define FAT32_ATTR_DIRECTORY 0x10u
#define FAT32_ATTR_VOLUME 0x08u

typedef struct {
    uint32_t cluster;
    uint32_t size;
    uint8_t attributes;
    char name[13];
} fat32_entry_t;

static fat32_info_t mounted;
static uint8_t mounted_ok;
static uint32_t fat_start;
static uint32_t fat_sectors;
static uint32_t data_start;
static uint32_t volume_end;

static uint16_t read16(const uint8_t* p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t read32(const uint8_t* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int power_of_two(uint32_t value)
{
    return value && !(value & (value - 1));
}

static int read_volume(uint32_t device, uint32_t partition_lba,
                       uint32_t partition_sectors, const uint8_t* boot)
{
    if (boot[510] != 0x55 || boot[511] != 0xAA) return 0;
    uint32_t bytes_per_sector = read16(&boot[11]);
    uint32_t sectors_per_cluster = boot[13];
    uint32_t reserved = read16(&boot[14]);
    uint32_t fat_count = boot[16];
    uint32_t root_entries = read16(&boot[17]);
    uint32_t total16 = read16(&boot[19]);
    uint32_t fat16 = read16(&boot[22]);
    uint32_t total32 = read32(&boot[32]);
    uint32_t fat32 = read32(&boot[36]);
    uint32_t root_cluster = read32(&boot[44]) & 0x0FFFFFFFu;
    uint32_t total = total16 ? total16 : total32;

    if (bytes_per_sector != ATA_SECTOR_SIZE || !power_of_two(sectors_per_cluster) ||
        sectors_per_cluster > 128 || reserved == 0 || fat_count == 0 ||
        fat_count > FAT32_MAX_FAT_COPIES || root_entries != 0 || fat16 != 0 ||
        fat32 == 0 || total == 0 || total > partition_sectors ||
        partition_lba > 0xFFFFFFFFu - total) return 0;

    if (fat32 > 0xFFFFFFFFu / fat_count) return 0;
    uint32_t all_fats = fat32 * fat_count;
    if (reserved > total ||
        all_fats > total - reserved) return 0;
    uint32_t data_sectors = total - reserved - all_fats;
    uint32_t clusters = data_sectors / sectors_per_cluster;
    if (clusters < 1 || clusters > 0x0FFFFFF5u || root_cluster < 2 ||
        root_cluster >= clusters + 2) return 0;
    uint32_t required_fat_sectors = (clusters + 2 + 127) / 128;
    if (fat32 < required_fat_sectors) return 0;

    mounted.device = device;
    mounted.partition_lba = partition_lba;
    mounted.total_sectors = total;
    mounted.cluster_count = clusters;
    mounted.sectors_per_cluster = sectors_per_cluster;
    mounted.root_cluster = root_cluster;
    fat_start = partition_lba + reserved;
    fat_sectors = fat32;
    data_start = fat_start + all_fats;
    volume_end = partition_lba + total;
    mounted_ok = 1;
    return 1;
}

int fat32_mount_device(uint32_t device)
{
    mounted_ok = 0;
    if (!ata_device_get(device)) return 0;

    uint8_t sector[ATA_SECTOR_SIZE];
    if (!ata_read_sector(device, 0, sector)) return 0;

    uint32_t disk_sectors = ata_device_get(device)->sectors;
    if (sector[510] == 0x55 && sector[511] == 0xAA) {
        for (uint32_t i = 0; i < 4; i++) {
            const uint8_t* partition = &sector[446 + i * 16];
            uint8_t type = partition[4];
            uint32_t start = read32(&partition[8]);
            uint32_t count = read32(&partition[12]);
            if (type == 0x05 || type == 0x0F || type == 0x85) continue;
            if ((type == 0x0B || type == 0x0C) && start && count &&
                start <= disk_sectors && count <= disk_sectors - start &&
                ata_read_sector(device, start, sector) &&
                read_volume(device, start, count, sector)) return 1;
        }
    }

    /* A FAT32 superfloppy has its BPB directly in sector zero. */
    if (!ata_read_sector(device, 0, sector)) return 0;
    return read_volume(device, 0, disk_sectors, sector);
}

int fat32_is_mounted(void)
{
    return mounted_ok;
}

const fat32_info_t* fat32_info(void)
{
    return mounted_ok ? &mounted : 0;
}

static uint32_t cluster_lba(uint32_t cluster)
{
    return data_start + (cluster - 2) * mounted.sectors_per_cluster;
}

static int next_cluster(uint32_t cluster, uint32_t* next)
{
    uint32_t fat_offset = cluster * 4;
    uint32_t fat_sector = fat_offset / ATA_SECTOR_SIZE;
    if (fat_sector >= fat_sectors) return 0;
    uint8_t sector[ATA_SECTOR_SIZE];
    if (!ata_read_sector(mounted.device, fat_start + fat_sector, sector)) return 0;
    uint32_t value = read32(&sector[fat_offset % ATA_SECTOR_SIZE]) & 0x0FFFFFFFu;
    if (value >= FAT32_EOC) {
        *next = 0;
        return 1;
    }
    if (value == FAT32_BAD_CLUSTER || value < 2 || value >= mounted.cluster_count + 2) return 0;
    *next = value;
    return 1;
}

static char upper_ascii(char c)
{
    if (c >= 'a' && c <= 'z') return (char)(c - ('a' - 'A'));
    return c;
}

static int name_equal(const char* a, const char* b)
{
    while (*a && *b) {
        if (upper_ascii(*a++) != upper_ascii(*b++)) return 0;
    }
    return *a == *b;
}

static void make_short_name(const uint8_t* raw, char* output)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < 8 && raw[i] != ' '; i++) output[n++] = (char)raw[i];
    uint32_t ext = 8;
    while (ext < 11 && raw[ext] == ' ') ext++;
    if (ext < 11) {
        output[n++] = '.';
        for (uint32_t i = ext; i < 11 && raw[i] != ' '; i++) output[n++] = (char)raw[i];
    }
    output[n] = '\0';
}

typedef int (*entry_visit_fn)(const fat32_entry_t* entry, void* context);

static int walk_directory(uint32_t first_cluster, entry_visit_fn visit, void* context)
{
    uint32_t cluster = first_cluster;
    for (uint32_t count = 0; count < mounted.cluster_count; count++) {
        if (cluster < 2 || cluster >= mounted.cluster_count + 2) return 0;
        uint32_t first_lba = cluster_lba(cluster);
        for (uint32_t s = 0; s < mounted.sectors_per_cluster; s++) {
            uint32_t lba = first_lba + s;
            if (lba >= volume_end) return 0;
            uint8_t sector[ATA_SECTOR_SIZE];
            if (!ata_read_sector(mounted.device, lba, sector)) return 0;
            for (uint32_t offset = 0; offset < ATA_SECTOR_SIZE; offset += 32) {
                const uint8_t* raw = &sector[offset];
                if (raw[0] == 0x00) return 1;
                if (raw[0] == 0xE5 || raw[11] == 0x0F || (raw[11] & FAT32_ATTR_VOLUME)) continue;
                fat32_entry_t entry;
                entry.cluster = ((uint32_t)read16(&raw[20]) << 16) | read16(&raw[26]);
                entry.size = read32(&raw[28]);
                entry.attributes = raw[11];
                make_short_name(raw, entry.name);
                if (entry.name[0] && !visit(&entry, context)) return 1;
            }
        }
        uint32_t next;
        if (!next_cluster(cluster, &next)) return 0;
        if (next == 0) return 1;
        cluster = next;
    }
    return 0;
}

typedef struct {
    const char* wanted;
    fat32_entry_t found;
    uint8_t matched;
} find_context_t;

static int find_visit(const fat32_entry_t* entry, void* opaque)
{
    find_context_t* context = (find_context_t*)opaque;
    if (name_equal(entry->name, context->wanted)) {
        context->found = *entry;
        context->matched = 1;
        return 0;
    }
    return 1;
}

static int find_in_directory(uint32_t cluster, const char* name, fat32_entry_t* found)
{
    find_context_t context;
    context.wanted = name;
    context.matched = 0;
    if (!walk_directory(cluster, find_visit, &context) || !context.matched) return 0;
    *found = context.found;
    return 1;
}

static int resolve_path(const char* path, fat32_entry_t* result, uint8_t* is_root)
{
    if (!mounted_ok || !path) return 0;
    uint32_t directory = mounted.root_cluster;
    uint32_t position = 0;
    while (path[position] == '/') position++;
    if (path[position] == '\0') {
        if (result) {
            result->cluster = directory;
            result->size = 0;
            result->attributes = FAT32_ATTR_DIRECTORY;
            result->name[0] = '/'; result->name[1] = '\0';
        }
        if (is_root) *is_root = 1;
        return 1;
    }

    for (;;) {
        char component[13];
        uint32_t length = 0;
        while (path[position] && path[position] != '/') {
            if (length >= sizeof(component) - 1) return 0;
            component[length++] = path[position++];
        }
        component[length] = '\0';
        while (path[position] == '/') position++;
        uint8_t final = path[position] == '\0';
        if (!length || !find_in_directory(directory, component, result)) return 0;
        if (!final) {
            if (!(result->attributes & FAT32_ATTR_DIRECTORY) || result->cluster < 2) return 0;
            directory = result->cluster;
        } else {
            if (is_root) *is_root = 0;
            return 1;
        }
    }
}

int fat32_is_directory(const char* path)
{
    fat32_entry_t entry;
    uint8_t root;
    if (!resolve_path(path, &entry, &root)) return 0;
    return root || (entry.attributes & FAT32_ATTR_DIRECTORY) != 0;
}

int fat32_exists(const char* path)
{
    fat32_entry_t entry;
    uint8_t root;
    return resolve_path(path, &entry, &root);
}

typedef struct {
    fat32_write_fn write;
    void* context;
} list_context_t;

static int list_visit(const fat32_entry_t* entry, void* opaque)
{
    list_context_t* context = (list_context_t*)opaque;
    context->write(entry->name, context->context);
    context->write((entry->attributes & FAT32_ATTR_DIRECTORY) ? "/  \n" : "\n", context->context);
    return 1;
}

int fat32_list(const char* path, fat32_write_fn write, void* context)
{
    if (!write) return 0;
    fat32_entry_t entry;
    uint8_t root;
    if (!resolve_path(path, &entry, &root) || (!root && !(entry.attributes & FAT32_ATTR_DIRECTORY))) return 0;
    list_context_t list = { write, context };
    uint32_t cluster = root ? mounted.root_cluster : entry.cluster;
    return walk_directory(cluster, list_visit, &list);
}

int fat32_cat(const char* path, fat32_write_fn write, void* context)
{
    if (!write) return 0;
    fat32_entry_t entry;
    uint8_t root;
    if (!resolve_path(path, &entry, &root) || root || (entry.attributes & FAT32_ATTR_DIRECTORY)) return 0;
    uint32_t remaining = entry.size;
    uint32_t cluster = entry.cluster;
    char output[65];
    uint32_t used = 0;
    for (uint32_t count = 0; remaining && count < mounted.cluster_count; count++) {
        if (cluster < 2 || cluster >= mounted.cluster_count + 2) return 0;
        uint32_t first_lba = cluster_lba(cluster);
        for (uint32_t s = 0; s < mounted.sectors_per_cluster && remaining; s++) {
            uint8_t sector[ATA_SECTOR_SIZE];
            if (!ata_read_sector(mounted.device, first_lba + s, sector)) return 0;
            uint32_t bytes = remaining < ATA_SECTOR_SIZE ? remaining : ATA_SECTOR_SIZE;
            for (uint32_t i = 0; i < bytes; i++) {
                char c = (char)sector[i];
                if (c == '\r') continue;
                if (c == '\0') c = '?';
                output[used++] = c;
                if (used == sizeof(output) - 1) {
                    output[used] = '\0';
                    write(output, context);
                    used = 0;
                }
            }
            remaining -= bytes;
        }
        if (remaining) {
            uint32_t next;
            if (!next_cluster(cluster, &next) || next == 0) return 0;
            cluster = next;
        }
    }
    if (remaining) return 0;
    if (used) {
        output[used] = '\0';
        write(output, context);
    }
    return 1;
}
