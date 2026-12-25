#ifndef NOVA_VFS_H
#define NOVA_VFS_H

#define NOVA_MAX_VFS_ENTRIES 128
#define NOVA_VFS_NAME_SIZE 32
#define NOVA_VFS_PATH_SIZE 128

#include <stdint.h>

void vfs_init(void);
int vfs_mkdir(const char* path);
int vfs_touch(const char* path);
int vfs_remove(const char* path);
int vfs_exists(const char* path);
const char* vfs_current_path(void);
int vfs_chdir(const char* path);
void vfs_list(void);
int vfs_is_persistent(void);
int vfs_cat(const char* path);

#endif
