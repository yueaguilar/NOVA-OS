#include "ata.h"

#define ATA_CACHE_ENTRIES 8
#define ATA_TIMEOUT 1000000u

#define ATA_REG_DATA       0
#define ATA_REG_ERROR      1
#define ATA_REG_FEATURES   1
#define ATA_REG_SECCOUNT   2
#define ATA_REG_LBA0       3
#define ATA_REG_LBA1       4
#define ATA_REG_LBA2       5
#define ATA_REG_HDDEVSEL   6
#define ATA_REG_COMMAND    7
#define ATA_REG_STATUS     7

#define ATA_CMD_READ       0x20
#define ATA_CMD_WRITE      0x30
#define ATA_CMD_IDENTIFY   0xEC
#define ATA_CMD_FLUSH      0xE7

#define ATA_SR_ERR  0x01
#define ATA_SR_DRQ  0x08
#define ATA_SR_DF   0x20
#define ATA_SR_BSY  0x80

typedef struct {
    uint8_t valid;
    uint8_t device;
    uint32_t lba;
    uint32_t age;
    uint8_t data[ATA_SECTOR_SIZE];
} ata_cache_entry_t;

static const uint16_t io_bases[2] = { 0x1F0, 0x170 };
static const uint16_t control_bases[2] = { 0x3F6, 0x376 };
static ata_device_t devices[ATA_MAX_DEVICES];
static ata_cache_entry_t cache[ATA_CACHE_ENTRIES];
static uint32_t device_count;
static uint32_t cache_age;

static uint8_t inb(uint16_t port)
{
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

static uint16_t inw(uint16_t port)
{
    uint16_t value;
    __asm__ volatile ("inw %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void outw(uint16_t port, uint16_t value)
{
    __asm__ volatile ("outw %0, %1" : : "a"(value), "Nd"(port));
}

static void insw(uint16_t port, void* buffer, uint32_t words)
{
    uint16_t* destination = (uint16_t*)buffer;
    for (uint32_t i = 0; i < words; i++) destination[i] = inw(port);
}

static void outsw(uint16_t port, const void* buffer, uint32_t words)
{
    const uint16_t* source = (const uint16_t*)buffer;
    for (uint32_t i = 0; i < words; i++) outw(port, source[i]);
}

static uint32_t irq_save(void)
{
    uint32_t flags;
    __asm__ volatile ("pushfl; popl %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static void irq_restore(uint32_t flags)
{
    if (flags & 0x200) __asm__ volatile ("sti" : : : "memory");
}

static uint8_t wait_status(uint16_t base, uint8_t required, uint8_t forbidden)
{
    for (uint32_t i = 0; i < ATA_TIMEOUT; i++) {
        uint8_t status = inb(base + ATA_REG_STATUS);
        if (status == 0xFF || (status & (ATA_SR_ERR | ATA_SR_DF))) return 0;
        if ((status & ATA_SR_BSY) == 0 &&
            (status & required) == required && (status & forbidden) == 0) return 1;
    }
    return 0;
}

static void io_delay(uint16_t control)
{
    (void)inb(control);
    (void)inb(control);
    (void)inb(control);
    (void)inb(control);
}

static uint8_t identify(uint32_t channel, uint32_t drive, ata_device_t* device)
{
    uint16_t base = io_bases[channel];
    uint16_t control = control_bases[channel];
    uint16_t identify_words[256];

    outb(control, 0x02);
    outb(base + ATA_REG_HDDEVSEL, (uint8_t)(0xA0 | (drive << 4)));
    io_delay(control);
    outb(base + ATA_REG_SECCOUNT, 0);
    outb(base + ATA_REG_LBA0, 0);
    outb(base + ATA_REG_LBA1, 0);
    outb(base + ATA_REG_LBA2, 0);
    outb(base + ATA_REG_COMMAND, ATA_CMD_IDENTIFY);

    uint8_t status = inb(base + ATA_REG_STATUS);
    if (status == 0 || status == 0xFF) return 0;

    for (uint32_t i = 0; i < ATA_TIMEOUT; i++) {
        status = inb(base + ATA_REG_STATUS);
        if (status & ATA_SR_ERR) return 0;
        if ((status & ATA_SR_BSY) == 0 && (status & ATA_SR_DRQ)) break;
        if (i + 1 == ATA_TIMEOUT) return 0;
    }

    /* ATAPI devices report a nonzero signature in the LBA mid/high registers. */
    if (inb(base + ATA_REG_LBA1) != 0 || inb(base + ATA_REG_LBA2) != 0) return 0;
    insw(base + ATA_REG_DATA, identify_words, 256);

    uint32_t sectors = (uint32_t)identify_words[60] |
                       ((uint32_t)identify_words[61] << 16);
    if (sectors == 0) return 0;

    device->present = 1;
    device->channel = (uint8_t)channel;
    device->drive = (uint8_t)drive;
    device->sectors = sectors;
    for (uint32_t i = 0; i < 20; i++) {
        device->model[i * 2] = (char)(identify_words[27 + i] >> 8);
        device->model[i * 2 + 1] = (char)(identify_words[27 + i] & 0xFF);
    }
    device->model[40] = '\0';
    for (int32_t i = 39; i >= 0 && device->model[i] == ' '; i--) device->model[i] = '\0';
    return 1;
}

void ata_init(void)
{
    uint32_t flags = irq_save();
    device_count = 0;
    cache_age = 0;
    for (uint32_t i = 0; i < ATA_MAX_DEVICES; i++) {
        devices[i].present = 0;
        devices[i].sectors = 0;
        devices[i].model[0] = '\0';
    }
    for (uint32_t i = 0; i < ATA_CACHE_ENTRIES; i++) cache[i].valid = 0;

    for (uint32_t channel = 0; channel < 2; channel++) {
        for (uint32_t drive = 0; drive < 2; drive++) {
            uint32_t index = channel * 2 + drive;
            if (identify(channel, drive, &devices[index])) device_count++;
        }
    }
    irq_restore(flags);
}

uint32_t ata_device_count(void)
{
    return device_count;
}

const ata_device_t* ata_device_get(uint32_t index)
{
    if (index >= ATA_MAX_DEVICES || !devices[index].present) return 0;
    return &devices[index];
}

static int raw_read(const ata_device_t* device, uint32_t lba, void* buffer)
{
    if (!device || !buffer || lba >= device->sectors || (lba & 0xF0000000u)) return 0;
    uint16_t base = io_bases[device->channel];
    uint16_t control = control_bases[device->channel];
    if (!wait_status(base, 0, ATA_SR_BSY)) return 0;

    outb(base + ATA_REG_HDDEVSEL, (uint8_t)(0xE0 | (device->drive << 4) | ((lba >> 24) & 0x0F)));
    io_delay(control);
    outb(base + ATA_REG_FEATURES, 0);
    outb(base + ATA_REG_SECCOUNT, 1);
    outb(base + ATA_REG_LBA0, (uint8_t)lba);
    outb(base + ATA_REG_LBA1, (uint8_t)(lba >> 8));
    outb(base + ATA_REG_LBA2, (uint8_t)(lba >> 16));
    outb(base + ATA_REG_COMMAND, ATA_CMD_READ);
    if (!wait_status(base, ATA_SR_DRQ, 0)) return 0;
    insw(base + ATA_REG_DATA, buffer, ATA_SECTOR_SIZE / 2);
    return wait_status(base, 0, ATA_SR_BSY);
}

static int raw_write(const ata_device_t* device, uint32_t lba, const void* buffer)
{
    if (!device || !buffer || lba >= device->sectors || (lba & 0xF0000000u)) return 0;
    uint16_t base = io_bases[device->channel];
    uint16_t control = control_bases[device->channel];
    if (!wait_status(base, 0, ATA_SR_BSY)) return 0;

    outb(base + ATA_REG_HDDEVSEL, (uint8_t)(0xE0 | (device->drive << 4) | ((lba >> 24) & 0x0F)));
    io_delay(control);
    outb(base + ATA_REG_FEATURES, 0);
    outb(base + ATA_REG_SECCOUNT, 1);
    outb(base + ATA_REG_LBA0, (uint8_t)lba);
    outb(base + ATA_REG_LBA1, (uint8_t)(lba >> 8));
    outb(base + ATA_REG_LBA2, (uint8_t)(lba >> 16));
    outb(base + ATA_REG_COMMAND, ATA_CMD_WRITE);
    if (!wait_status(base, ATA_SR_DRQ, 0)) return 0;
    outsw(base + ATA_REG_DATA, buffer, ATA_SECTOR_SIZE / 2);
    outb(base + ATA_REG_COMMAND, ATA_CMD_FLUSH);
    return wait_status(base, 0, ATA_SR_BSY);
}

int ata_read_sector(uint32_t device_index, uint32_t lba, void* buffer)
{
    if (device_index >= ATA_MAX_DEVICES || !devices[device_index].present || !buffer) return 0;
    uint32_t flags = irq_save();
    for (uint32_t i = 0; i < ATA_CACHE_ENTRIES; i++) {
        if (cache[i].valid && cache[i].device == device_index && cache[i].lba == lba) {
            cache[i].age = ++cache_age;
            uint8_t* destination = (uint8_t*)buffer;
            for (uint32_t j = 0; j < ATA_SECTOR_SIZE; j++) destination[j] = cache[i].data[j];
            irq_restore(flags);
            return 1;
        }
    }

    uint32_t victim = 0;
    for (uint32_t i = 1; i < ATA_CACHE_ENTRIES; i++) {
        if (!cache[i].valid || (cache[victim].valid && cache[i].age < cache[victim].age)) victim = i;
    }
    if (!raw_read(&devices[device_index], lba, cache[victim].data)) {
        cache[victim].valid = 0;
        irq_restore(flags);
        return 0;
    }
    cache[victim].valid = 1;
    cache[victim].device = (uint8_t)device_index;
    cache[victim].lba = lba;
    cache[victim].age = ++cache_age;
    uint8_t* destination = (uint8_t*)buffer;
    for (uint32_t j = 0; j < ATA_SECTOR_SIZE; j++) destination[j] = cache[victim].data[j];
    irq_restore(flags);
    return 1;
}

int ata_write_sector(uint32_t device_index, uint32_t lba, const void* buffer)
{
    if (device_index >= ATA_MAX_DEVICES || !devices[device_index].present || !buffer) return 0;
    uint32_t flags = irq_save();
    if (!raw_write(&devices[device_index], lba, buffer)) {
        irq_restore(flags);
        return 0;
    }

    for (uint32_t i = 0; i < ATA_CACHE_ENTRIES; i++) {
        if (cache[i].valid && cache[i].device == device_index && cache[i].lba == lba) {
            const uint8_t* source = (const uint8_t*)buffer;
            for (uint32_t j = 0; j < ATA_SECTOR_SIZE; j++) cache[i].data[j] = source[j];
            cache[i].age = ++cache_age;
            irq_restore(flags);
            return 1;
        }
    }
    irq_restore(flags);
    return 1;
}
