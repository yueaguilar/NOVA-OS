#include "vfs.h"
#include "fat32.h"
#include "ata.h"

typedef struct {
    char path[NOVA_VFS_PATH_SIZE];
    uint8_t is_directory;
    uint8_t in_use;
} vfs_entry_t;

static vfs_entry_t entries[NOVA_MAX_VFS_ENTRIES];
static char current_path[NOVA_VFS_PATH_SIZE] = "/";

extern void nova_fs_write(const char* text);

static void fat_write_adapter(const char* text, void* context)
{
    (void)context;
    nova_fs_write(text);
}

static void copy_string(char* destination, const char* source, uint32_t size)
{
    uint32_t i = 0;
    while (i + 1 < size && source[i]) {
        destination[i] = source[i];
        i++;
    }
    destination[i] = '\0';
}

static int string_equal(const char* a, const char* b)
{
    while (*a && *b) {
        if (*a++ != *b++) return 0;
    }
    return *a == *b;
}

static int find_entry(const char* path)
{
    for (uint32_t i = 0; i < NOVA_MAX_VFS_ENTRIES; i++) {
        if (entries[i].in_use && string_equal(entries[i].path, path)) {
            return (int)i;
        }
    }
    return -1;
}

static void normalize_absolute(char* output, const char* path, uint32_t size)
{
    if (path[0] == '/') {
        copy_string(output, path, size);
        return;
    }

    copy_string(output, current_path, size);

    uint32_t length = 0;
    while (length + 1 < size && output[length]) length++;

    if (length == 0 || output[length - 1] != '/') {
        if (length + 1 < size) output[length++] = '/';
    }

    copy_string(output + length, path, size - length);
}

void vfs_init(void)
{
    for (uint32_t i = 0; i < NOVA_MAX_VFS_ENTRIES; i++) {
        entries[i].in_use = 0;
        entries[i].is_directory = 0;
        entries[i].path[0] = '\0';
    }

    copy_string(current_path, "/", sizeof(current_path));

    entries[0].in_use = 1;
    entries[0].is_directory = 1;
    copy_string(entries[0].path, "/", sizeof(entries[0].path));

    const char* defaults[] = {
        "/system", "/applications", "/users", "/boot",
        "/devices", "/configuration", "/logs", "/temporary",
        "/users/usuario", "/users/usuario/desktop",
        "/users/usuario/documents", "/users/usuario/downloads",
        "/users/usuario/pictures"
    };

    for (uint32_t i = 0; i < sizeof(defaults) / sizeof(defaults[0]); i++) {
        vfs_mkdir(defaults[i]);
    }

    for (uint32_t i = 0; i < ATA_MAX_DEVICES; i++) {
        if (ata_device_get(i) && fat32_mount_device(i)) break;
    }
}

int vfs_mkdir(const char* path)
{
    if (fat32_is_mounted()) return 0;
    char absolute[NOVA_VFS_PATH_SIZE];
    normalize_absolute(absolute, path, sizeof(absolute));

    if (find_entry(absolute) >= 0) return 0;

    for (uint32_t i = 0; i < NOVA_MAX_VFS_ENTRIES; i++) {
        if (!entries[i].in_use) {
            entries[i].in_use = 1;
            entries[i].is_directory = 1;
            copy_string(entries[i].path, absolute, sizeof(entries[i].path));
            return 1;
        }
    }

    return 0;
}

int vfs_touch(const char* path)
{
    if (fat32_is_mounted()) return 0;
    char absolute[NOVA_VFS_PATH_SIZE];
    normalize_absolute(absolute, path, sizeof(absolute));

    if (find_entry(absolute) >= 0) return 0;

    for (uint32_t i = 0; i < NOVA_MAX_VFS_ENTRIES; i++) {
        if (!entries[i].in_use) {
            entries[i].in_use = 1;
            entries[i].is_directory = 0;
            copy_string(entries[i].path, absolute, sizeof(entries[i].path));
            return 1;
        }
    }

    return 0;
}

int vfs_remove(const char* path)
{
    if (fat32_is_mounted()) return 0;
    char absolute[NOVA_VFS_PATH_SIZE];
    normalize_absolute(absolute, path, sizeof(absolute));

    int index = find_entry(absolute);
    if (index < 0) return 0;

    entries[index].in_use = 0;
    entries[index].path[0] = '\0';
    return 1;
}

int vfs_exists(const char* path)
{
    char absolute[NOVA_VFS_PATH_SIZE];
    normalize_absolute(absolute, path, sizeof(absolute));
    if (fat32_is_mounted()) return fat32_exists(absolute);
    return find_entry(absolute) >= 0;
}

const char* vfs_current_path(void)
{
    return current_path;
}

int vfs_chdir(const char* path)
{
    if (string_equal(path, "..")) {
        uint32_t length = 0;
        while (current_path[length]) length++;
        while (length > 1 && current_path[length - 1] != '/') length--;
        if (length > 1) length--;
        current_path[length] = '\0';
        return 1;
    }

    char absolute[NOVA_VFS_PATH_SIZE];
    normalize_absolute(absolute, path, sizeof(absolute));

    if (fat32_is_mounted()) {
        if (fat32_is_directory(absolute)) {
            copy_string(current_path, absolute, sizeof(current_path));
            return 1;
        }
        return 0;
    }

    int index = find_entry(absolute);
    if (index >= 0 && entries[index].is_directory) {
        copy_string(current_path, absolute, sizeof(current_path));
        return 1;
    }

    return 0;
}

void vfs_list(void)
{
    if (fat32_is_mounted()) {
        fat32_list(current_path, fat_write_adapter, 0);
        return;
    }
    uint32_t prefix_length = 0;
    while (current_path[prefix_length]) prefix_length++;

    for (uint32_t i = 0; i < NOVA_MAX_VFS_ENTRIES; i++) {
        if (!entries[i].in_use) continue;

        const char* path = entries[i].path;
        int matches = 1;

        if (prefix_length == 1) {
            if (path[0] != '/' || path[1] == '\0') matches = 0;
        }
        else {
            for (uint32_t j = 0; j < prefix_length; j++) {
                if (path[j] != current_path[j]) matches = 0;
            }

            if (matches && path[prefix_length] != '/' && path[prefix_length] != '\0') {
                matches = 0;
            }
        }

        if (matches && path[0] != '\0') {
            const char* name = path;
            if (prefix_length == 1) name = path + 1;
            else name = path + prefix_length + (path[prefix_length] == '/' ? 1 : 0);

            if (*name) {
                nova_fs_write(name);
                nova_fs_write(entries[i].is_directory ? "/  " : "   ");
            }
        }
    }

    nova_fs_write("\n");
}

int vfs_is_persistent(void)
{
    return fat32_is_mounted();
}

int vfs_cat(const char* path)
{
    if (!fat32_is_mounted()) return 0;
    char absolute[NOVA_VFS_PATH_SIZE];
    normalize_absolute(absolute, path, sizeof(absolute));
    return fat32_cat(absolute, fat_write_adapter, 0);
}
