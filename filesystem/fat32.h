#ifndef NOVA_FAT32_H
#define NOVA_FAT32_H

#include <stdint.h>

typedef void (*fat32_write_fn)(const char* text, void* context);

typedef struct {
    uint32_t device;
    uint32_t partition_lba;
    uint32_t total_sectors;
    uint32_t cluster_count;
    uint32_t sectors_per_cluster;
    uint32_t root_cluster;
} fat32_info_t;

int fat32_mount_device(uint32_t device);
int fat32_is_mounted(void);
const fat32_info_t* fat32_info(void);
int fat32_is_directory(const char* path);
int fat32_exists(const char* path);
int fat32_list(const char* path, fat32_write_fn write, void* context);
int fat32_cat(const char* path, fat32_write_fn write, void* context);

#endif
