#ifndef NOVA_ATA_H
#define NOVA_ATA_H

#include <stdint.h>

#define ATA_MAX_DEVICES 4
#define ATA_SECTOR_SIZE 512

typedef struct {
    uint8_t present;
    uint8_t channel;
    uint8_t drive;
    uint32_t sectors;
    char model[41];
} ata_device_t;

void ata_init(void);
uint32_t ata_device_count(void);
const ata_device_t* ata_device_get(uint32_t index);
int ata_read_sector(uint32_t device, uint32_t lba, void* buffer);
int ata_write_sector(uint32_t device, uint32_t lba, const void* buffer);

#endif
