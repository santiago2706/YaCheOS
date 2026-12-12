#ifndef YACHEOS_VFS_H
#define YACHEOS_VFS_H

/*
 * VFS de YaCheOS: disco virtual en memoria con inodos, bloques de 1 KB y
 * mapa de bits explicito. Sin dependencias del resto de core_c.
 *
 * Disco: 256 bloques x 1024 B = 256 KB.
 * Archivo maximo: 64 KB = 12 bloques directos + 52 por un bloque indirecto simple
 * (65 bloques en disco, contando el indirecto).
 * Directorio: tabla de entradas de 32 B (nombre[28] + inodo u32 LE) en bloques directos.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VFS_BLOCK_SIZE 1024
#define VFS_NUM_BLOCKS 256
#define VFS_MAX_INODES 64
#define VFS_DIRECT_BLOCKS 12
#define VFS_INDIRECT_ENTRIES (VFS_BLOCK_SIZE / 2) /* punteros u16 por bloque indirecto */
#define VFS_MAX_FILE_SIZE 65536
#define VFS_MAX_FILE_BLOCKS (VFS_MAX_FILE_SIZE / VFS_BLOCK_SIZE)
#define VFS_NAME_MAX 27
#define VFS_OWNER_MAX 16
#define VFS_PATH_MAX 256
#define VFS_MAX_DEPTH 32
#define VFS_DIRENT_SIZE 32
#define VFS_NO_BLOCK (-1)
#define VFS_ROOT_INODE 0

#define VFS_PERM_FILE_DEFAULT 0644
#define VFS_PERM_DIR_DEFAULT 0755
#define VFS_DEFAULT_OWNER "root"

typedef enum {
    VFS_TYPE_FILE = 1,
    VFS_TYPE_DIR = 2
} VfsType;

typedef enum {
    VFS_OK = 0,
    VFS_ERR_INVALID_ARG,
    VFS_ERR_INVALID_PATH,
    VFS_ERR_NAME_TOO_LONG,
    VFS_ERR_NOT_FOUND,
    VFS_ERR_EXISTS,
    VFS_ERR_NOT_DIR,
    VFS_ERR_IS_DIR,
    VFS_ERR_NOT_EMPTY,
    VFS_ERR_FILE_TOO_BIG,
    VFS_ERR_NO_SPACE,
    VFS_ERR_NO_INODES,
    VFS_ERR_BUFFER_SMALL,
    VFS_ERR_ROOT,
    VFS_ERR_IO,
    VFS_ERR_CORRUPT,
    VFS_ERR_NO_MEMORY
} VfsStatus;

typedef struct VfsInode {
    uint16_t id;
    bool used;
    VfsType type;
    uint32_t size;        /* bytes (archivo) o bytes de la tabla de entradas (directorio) */
    uint16_t permissions; /* octal; listo para chmod/chown en Sprint 4 */
    char owner[VFS_OWNER_MAX];
    int16_t direct[VFS_DIRECT_BLOCKS]; /* VFS_NO_BLOCK si no se usa */
    int16_t indirect;                  /* bloque de punteros u16 LE (0xFFFF = libre) */
} VfsInode;

typedef struct Vfs {
    uint8_t block_bitmap[VFS_NUM_BLOCKS / 8]; /* bit=1: bloque ocupado */
    VfsInode inodes[VFS_MAX_INODES];
    uint8_t *disk; /* VFS_NUM_BLOCKS * VFS_BLOCK_SIZE bytes, propiedad del Vfs */
} Vfs;

typedef struct VfsEntryInfo {
    char name[VFS_NAME_MAX + 1];
    VfsType type;
    uint32_t size;
    uint16_t permissions;
    uint16_t inode;
    char owner[VFS_OWNER_MAX];
} VfsEntryInfo;

typedef struct VfsUsage {
    int block_size;
    int total_blocks;
    int used_blocks;
    int free_blocks;
    int total_inodes;
    int used_inodes;
    int free_inodes;
    int max_file_size;
} VfsUsage;

const char *vfs_strerror(VfsStatus status);
const char *vfs_status_name(VfsStatus status);

/* vfs_init crea un disco nuevo con "/" (no llamar dos veces sin vfs_destroy). */
VfsStatus vfs_init(Vfs *vfs);
void vfs_destroy(Vfs *vfs);

VfsStatus vfs_mkdir(Vfs *vfs, const char *path);
/* Crea o sobrescribe. Atomico: si falla (tamano/espacio/inodos) no modifica nada. */
VfsStatus vfs_write(Vfs *vfs, const char *path, const void *data, size_t size);
/* out_size recibe el tamano real (tambien con VFS_ERR_BUFFER_SMALL). */
VfsStatus vfs_read(const Vfs *vfs, const char *path, void *out_buf, size_t max_len, size_t *out_size);
/* Elimina archivo o directorio vacio, liberando bloques e inodo. */
VfsStatus vfs_delete(Vfs *vfs, const char *path);
/* Entradas ordenadas por nombre. count recibe el total (tambien con BUFFER_SMALL). */
VfsStatus vfs_list(const Vfs *vfs, const char *path, VfsEntryInfo *out, int max_entries, int *count);

VfsStatus vfs_usage(const Vfs *vfs, VfsUsage *out);
int vfs_free_blocks(const Vfs *vfs);
/* Bloques de disco que ocupa un archivo de `size` bytes (datos + indirecto). */
uint32_t vfs_blocks_required(uint32_t size);

/*
 * Imagen en disco (little-endian, cabecera "YVFS" v1). Guardado atomico via
 * <ruta>.tmp + rename. vfs_load_image reemplaza el estado solo si la imagen es
 * valida y consistente; `vfs` debe estar inicializado con vfs_init o a cero.
 */
VfsStatus vfs_save_image(const Vfs *vfs, const char *path);
VfsStatus vfs_load_image(Vfs *vfs, const char *path);

#endif /* YACHEOS_VFS_H */
