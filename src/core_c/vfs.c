#include "vfs.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BITMAP_BYTES (VFS_NUM_BLOCKS / 8)
#define DISK_BYTES ((size_t)VFS_NUM_BLOCKS * VFS_BLOCK_SIZE)
#define DIRENTS_PER_BLOCK (VFS_BLOCK_SIZE / VFS_DIRENT_SIZE)
#define DIRENT_NAME_BYTES 28
#define NO_PTR 0xFFFFu

/* Formato de imagen (little-endian) */
#define IMG_HEADER_BYTES 12
#define IMG_INODE_BYTES 52
#define IMG_VERSION 1
#define IMG_BITMAP_OFF IMG_HEADER_BYTES
#define IMG_INODES_OFF (IMG_BITMAP_OFF + BITMAP_BYTES)
#define IMG_DISK_OFF (IMG_INODES_OFF + VFS_MAX_INODES * IMG_INODE_BYTES)
#define IMG_TOTAL_BYTES (IMG_DISK_OFF + DISK_BYTES)

typedef struct ParsedPath {
    int n;
    char names[VFS_MAX_DEPTH][VFS_NAME_MAX + 1];
} ParsedPath;

/* ---------- utilidades de bajo nivel ---------- */

static void put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

static uint16_t get16(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool bit_test(const uint8_t *bm, int b) { return (bm[b >> 3] >> (b & 7)) & 1; }
static void bit_set(uint8_t *bm, int b) { bm[b >> 3] |= (uint8_t)(1u << (b & 7)); }
static void bit_clear(uint8_t *bm, int b) { bm[b >> 3] &= (uint8_t)~(1u << (b & 7)); }

static uint8_t *block_ptr(const Vfs *v, int b) {
    return v->disk + (size_t)b * VFS_BLOCK_SIZE;
}

static int alloc_block(Vfs *v) {
    for (int b = 0; b < VFS_NUM_BLOCKS; b++) {
        if (!bit_test(v->block_bitmap, b)) {
            bit_set(v->block_bitmap, b);
            memset(block_ptr(v, b), 0, VFS_BLOCK_SIZE);
            return b;
        }
    }
    return VFS_NO_BLOCK;
}

/* Libera y borra el contenido: un bloque reutilizado nunca expone datos ajenos. */
static void release_block(Vfs *v, int b) {
    if (b < 0 || b >= VFS_NUM_BLOCKS) return;
    memset(block_ptr(v, b), 0, VFS_BLOCK_SIZE);
    bit_clear(v->block_bitmap, b);
}

static void reset_inode(Vfs *v, int i) {
    VfsInode *ino = &v->inodes[i];
    memset(ino, 0, sizeof(*ino));
    ino->id = (uint16_t)i;
    for (int d = 0; d < VFS_DIRECT_BLOCKS; d++) ino->direct[d] = VFS_NO_BLOCK;
    ino->indirect = VFS_NO_BLOCK;
}

static uint16_t table_get(const Vfs *v, int ind, int k) {
    return get16(block_ptr(v, ind) + 2 * k);
}

static void table_set(Vfs *v, int ind, int k, uint16_t val) {
    put16(block_ptr(v, ind) + 2 * k, val);
}

static int inode_count_blocks(const Vfs *v, const VfsInode *ino) {
    int count = 0;
    for (int d = 0; d < VFS_DIRECT_BLOCKS; d++) {
        if (ino->direct[d] != VFS_NO_BLOCK) count++;
    }
    if (ino->indirect != VFS_NO_BLOCK) {
        count++;
        for (int k = 0; k < VFS_INDIRECT_ENTRIES; k++) {
            if (table_get(v, ino->indirect, k) != NO_PTR) count++;
        }
    }
    return count;
}

static void inode_release_blocks(Vfs *v, VfsInode *ino) {
    for (int d = 0; d < VFS_DIRECT_BLOCKS; d++) {
        release_block(v, ino->direct[d]);
        ino->direct[d] = VFS_NO_BLOCK;
    }
    if (ino->indirect != VFS_NO_BLOCK) {
        for (int k = 0; k < VFS_INDIRECT_ENTRIES; k++) {
            uint16_t e = table_get(v, ino->indirect, k);
            if (e != NO_PTR) release_block(v, e);
        }
        release_block(v, ino->indirect);
        ino->indirect = VFS_NO_BLOCK;
    }
    ino->size = 0;
}

/* Bloque de datos numero i del inodo, o VFS_NO_BLOCK. */
static int inode_data_block(const Vfs *v, const VfsInode *ino, size_t i) {
    if (i < VFS_DIRECT_BLOCKS) return ino->direct[i];
    if (ino->indirect == VFS_NO_BLOCK) return VFS_NO_BLOCK;
    uint16_t e = table_get(v, ino->indirect, (int)(i - VFS_DIRECT_BLOCKS));
    return e == NO_PTR ? VFS_NO_BLOCK : (int)e;
}

/* ---------- directorios ---------- */

static int dir_entry_count(const VfsInode *d) { return (int)(d->size / VFS_DIRENT_SIZE); }

static uint8_t *dir_entry(const Vfs *v, const VfsInode *d, int idx) {
    return block_ptr(v, d->direct[idx / DIRENTS_PER_BLOCK]) + (idx % DIRENTS_PER_BLOCK) * VFS_DIRENT_SIZE;
}

static int dir_find_index(const Vfs *v, const VfsInode *d, const char *name) {
    int count = dir_entry_count(d);
    for (int i = 0; i < count; i++) {
        if (strncmp((const char *)dir_entry(v, d, i), name, DIRENT_NAME_BYTES) == 0) return i;
    }
    return -1;
}

static int dir_lookup(const Vfs *v, const VfsInode *d, const char *name) {
    int idx = dir_find_index(v, d, name);
    return idx < 0 ? -1 : (int)get32(dir_entry(v, d, idx) + DIRENT_NAME_BYTES);
}

/* Las entradas estan compactadas; un bloque nuevo solo hace falta al llenar el ultimo. */
static bool dir_needs_block(const VfsInode *d) { return d->size % VFS_BLOCK_SIZE == 0; }

static bool dir_has_capacity(const VfsInode *d) {
    return dir_entry_count(d) < VFS_DIRECT_BLOCKS * DIRENTS_PER_BLOCK;
}

static VfsStatus dir_add(Vfs *v, VfsInode *d, const char *name, int child) {
    int idx = dir_entry_count(d);
    if (idx >= VFS_DIRECT_BLOCKS * DIRENTS_PER_BLOCK) return VFS_ERR_NO_SPACE;
    if (idx % DIRENTS_PER_BLOCK == 0) {
        int b = alloc_block(v);
        if (b < 0) return VFS_ERR_NO_SPACE;
        d->direct[idx / DIRENTS_PER_BLOCK] = (int16_t)b;
    }
    uint8_t *e = dir_entry(v, d, idx);
    memset(e, 0, VFS_DIRENT_SIZE);
    memcpy(e, name, strlen(name));
    put32(e + DIRENT_NAME_BYTES, (uint32_t)child);
    d->size += VFS_DIRENT_SIZE;
    return VFS_OK;
}

static void dir_remove(Vfs *v, VfsInode *d, int idx) {
    int last = dir_entry_count(d) - 1;
    if (idx != last) memcpy(dir_entry(v, d, idx), dir_entry(v, d, last), VFS_DIRENT_SIZE);
    memset(dir_entry(v, d, last), 0, VFS_DIRENT_SIZE);
    d->size -= VFS_DIRENT_SIZE;
    if (d->size % VFS_BLOCK_SIZE == 0) {
        int blk = (int)(d->size / VFS_BLOCK_SIZE);
        release_block(v, d->direct[blk]);
        d->direct[blk] = VFS_NO_BLOCK;
    }
}

/* ---------- rutas ---------- */

static VfsStatus parse_path(const char *path, ParsedPath *pp) {
    if (!path || !pp) return VFS_ERR_INVALID_ARG;
    if (path[0] != '/' || strlen(path) >= VFS_PATH_MAX) return VFS_ERR_INVALID_PATH;
    pp->n = 0;
    const char *p = path;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        const char *s = p;
        while (*p && *p != '/') p++;
        size_t len = (size_t)(p - s);
        if ((len == 1 && s[0] == '.') || (len == 2 && s[0] == '.' && s[1] == '.')) return VFS_ERR_INVALID_PATH;
        if (len > VFS_NAME_MAX) return VFS_ERR_NAME_TOO_LONG;
        for (size_t i = 0; i < len; i++) {
            unsigned char c = (unsigned char)s[i];
            if (c < 0x20 || c == 0x7F) return VFS_ERR_INVALID_PATH;
        }
        if (pp->n >= VFS_MAX_DEPTH) return VFS_ERR_INVALID_PATH;
        memcpy(pp->names[pp->n], s, len);
        pp->names[pp->n][len] = '\0';
        pp->n++;
    }
    return VFS_OK;
}

/* Recorre los primeros `count` componentes; todos deben ser directorios. */
static VfsStatus walk_dirs(const Vfs *v, const ParsedPath *pp, int count, int *out_ino) {
    int cur = VFS_ROOT_INODE;
    for (int i = 0; i < count; i++) {
        int child = dir_lookup(v, &v->inodes[cur], pp->names[i]);
        if (child < 0) return VFS_ERR_NOT_FOUND;
        if (v->inodes[child].type != VFS_TYPE_DIR) return VFS_ERR_NOT_DIR;
        cur = child;
    }
    *out_ino = cur;
    return VFS_OK;
}

static VfsStatus find_inode(const Vfs *v, const ParsedPath *pp, int *out_ino) {
    if (pp->n == 0) {
        *out_ino = VFS_ROOT_INODE;
        return VFS_OK;
    }
    int parent;
    VfsStatus st = walk_dirs(v, pp, pp->n - 1, &parent);
    if (st != VFS_OK) return st;
    int child = dir_lookup(v, &v->inodes[parent], pp->names[pp->n - 1]);
    if (child < 0) return VFS_ERR_NOT_FOUND;
    *out_ino = child;
    return VFS_OK;
}

static int find_free_inode(const Vfs *v) {
    for (int i = 0; i < VFS_MAX_INODES; i++) {
        if (!v->inodes[i].used) return i;
    }
    return -1;
}

static bool vfs_ready(const Vfs *v) { return v && v->disk; }

/* ---------- mensajes ---------- */

const char *vfs_status_name(VfsStatus status) {
    switch (status) {
        case VFS_OK: return "OK";
        case VFS_ERR_INVALID_ARG: return "INVALID_ARG";
        case VFS_ERR_INVALID_PATH: return "INVALID_PATH";
        case VFS_ERR_NAME_TOO_LONG: return "NAME_TOO_LONG";
        case VFS_ERR_NOT_FOUND: return "NOT_FOUND";
        case VFS_ERR_EXISTS: return "EXISTS";
        case VFS_ERR_NOT_DIR: return "NOT_DIR";
        case VFS_ERR_IS_DIR: return "IS_DIR";
        case VFS_ERR_NOT_EMPTY: return "NOT_EMPTY";
        case VFS_ERR_FILE_TOO_BIG: return "FILE_TOO_BIG";
        case VFS_ERR_NO_SPACE: return "NO_SPACE";
        case VFS_ERR_NO_INODES: return "NO_INODES";
        case VFS_ERR_BUFFER_SMALL: return "BUFFER_SMALL";
        case VFS_ERR_ROOT: return "ROOT_PROTECTED";
        case VFS_ERR_IO: return "IO_ERROR";
        case VFS_ERR_CORRUPT: return "CORRUPT_IMAGE";
        case VFS_ERR_NO_MEMORY: return "NO_MEMORY";
    }
    return "UNKNOWN";
}

const char *vfs_strerror(VfsStatus status) {
    switch (status) {
        case VFS_OK: return "operacion exitosa";
        case VFS_ERR_INVALID_ARG: return "argumento invalido";
        case VFS_ERR_INVALID_PATH: return "ruta invalida (debe ser absoluta, sin '.' ni '..', max 32 niveles)";
        case VFS_ERR_NAME_TOO_LONG: return "nombre demasiado largo (maximo 27 caracteres)";
        case VFS_ERR_NOT_FOUND: return "no existe el archivo o directorio";
        case VFS_ERR_EXISTS: return "ya existe";
        case VFS_ERR_NOT_DIR: return "un componente de la ruta no es un directorio";
        case VFS_ERR_IS_DIR: return "la ruta es un directorio";
        case VFS_ERR_NOT_EMPTY: return "el directorio no esta vacio";
        case VFS_ERR_FILE_TOO_BIG: return "el archivo excede el maximo de 65536 bytes (64 KB)";
        case VFS_ERR_NO_SPACE: return "no hay bloques libres suficientes en el disco virtual";
        case VFS_ERR_NO_INODES: return "no quedan inodos libres";
        case VFS_ERR_BUFFER_SMALL: return "el buffer es demasiado pequeno";
        case VFS_ERR_ROOT: return "no se puede eliminar el directorio raiz";
        case VFS_ERR_IO: return "error de entrada/salida";
        case VFS_ERR_CORRUPT: return "imagen de disco corrupta o incompatible";
        case VFS_ERR_NO_MEMORY: return "sin memoria";
    }
    return "error desconocido";
}

/* ---------- ciclo de vida ---------- */

VfsStatus vfs_init(Vfs *vfs) {
    if (!vfs) return VFS_ERR_INVALID_ARG;
    memset(vfs, 0, sizeof(*vfs));
    vfs->disk = calloc(1, DISK_BYTES);
    if (!vfs->disk) return VFS_ERR_NO_MEMORY;
    for (int i = 0; i < VFS_MAX_INODES; i++) reset_inode(vfs, i);
    VfsInode *root = &vfs->inodes[VFS_ROOT_INODE];
    root->used = true;
    root->type = VFS_TYPE_DIR;
    root->permissions = VFS_PERM_DIR_DEFAULT;
    snprintf(root->owner, sizeof(root->owner), "%s", VFS_DEFAULT_OWNER);
    return VFS_OK;
}

void vfs_destroy(Vfs *vfs) {
    if (!vfs) return;
    free(vfs->disk);
    memset(vfs, 0, sizeof(*vfs));
}

int vfs_free_blocks(const Vfs *vfs) {
    int free_blocks = 0;
    for (int b = 0; b < VFS_NUM_BLOCKS; b++) {
        if (!bit_test(vfs->block_bitmap, b)) free_blocks++;
    }
    return free_blocks;
}

uint32_t vfs_blocks_required(uint32_t size) {
    uint32_t n = (size + VFS_BLOCK_SIZE - 1) / VFS_BLOCK_SIZE;
    return n + (n > VFS_DIRECT_BLOCKS ? 1u : 0u);
}

VfsStatus vfs_usage(const Vfs *vfs, VfsUsage *out) {
    if (!vfs_ready(vfs) || !out) return VFS_ERR_INVALID_ARG;
    out->block_size = VFS_BLOCK_SIZE;
    out->total_blocks = VFS_NUM_BLOCKS;
    out->free_blocks = vfs_free_blocks(vfs);
    out->used_blocks = VFS_NUM_BLOCKS - out->free_blocks;
    out->total_inodes = VFS_MAX_INODES;
    out->used_inodes = 0;
    for (int i = 0; i < VFS_MAX_INODES; i++) {
        if (vfs->inodes[i].used) out->used_inodes++;
    }
    out->free_inodes = VFS_MAX_INODES - out->used_inodes;
    out->max_file_size = VFS_MAX_FILE_SIZE;
    return VFS_OK;
}

/* ---------- operaciones ---------- */

VfsStatus vfs_mkdir(Vfs *vfs, const char *path) {
    if (!vfs_ready(vfs) || !path) return VFS_ERR_INVALID_ARG;
    ParsedPath pp;
    VfsStatus st = parse_path(path, &pp);
    if (st != VFS_OK) return st;
    if (pp.n == 0) return VFS_ERR_EXISTS;

    int parent;
    st = walk_dirs(vfs, &pp, pp.n - 1, &parent);
    if (st != VFS_OK) return st;
    VfsInode *pd = &vfs->inodes[parent];
    if (dir_lookup(vfs, pd, pp.names[pp.n - 1]) >= 0) return VFS_ERR_EXISTS;

    int slot = find_free_inode(vfs);
    if (slot < 0) return VFS_ERR_NO_INODES;
    if (!dir_has_capacity(pd)) return VFS_ERR_NO_SPACE;
    if (dir_needs_block(pd) && vfs_free_blocks(vfs) < 1) return VFS_ERR_NO_SPACE;

    reset_inode(vfs, slot);
    VfsInode *ino = &vfs->inodes[slot];
    ino->used = true;
    ino->type = VFS_TYPE_DIR;
    ino->permissions = VFS_PERM_DIR_DEFAULT;
    snprintf(ino->owner, sizeof(ino->owner), "%s", VFS_DEFAULT_OWNER);
    st = dir_add(vfs, pd, pp.names[pp.n - 1], slot);
    if (st != VFS_OK) reset_inode(vfs, slot);
    return st;
}

static VfsStatus fill_file(Vfs *v, VfsInode *ino, const uint8_t *data, size_t size) {
    size_t nb = (size + VFS_BLOCK_SIZE - 1) / VFS_BLOCK_SIZE;
    for (size_t i = 0; i < nb; i++) {
        int b = alloc_block(v);
        if (b < 0) return VFS_ERR_NO_SPACE;
        if (i < VFS_DIRECT_BLOCKS) {
            ino->direct[i] = (int16_t)b;
        } else {
            if (ino->indirect == VFS_NO_BLOCK) {
                int ib = alloc_block(v);
                if (ib < 0) {
                    release_block(v, b);
                    return VFS_ERR_NO_SPACE;
                }
                memset(block_ptr(v, ib), 0xFF, VFS_BLOCK_SIZE); /* todas las entradas = NO_PTR */
                ino->indirect = (int16_t)ib;
            }
            table_set(v, ino->indirect, (int)(i - VFS_DIRECT_BLOCKS), (uint16_t)b);
        }
        size_t chunk = size - i * VFS_BLOCK_SIZE;
        if (chunk > VFS_BLOCK_SIZE) chunk = VFS_BLOCK_SIZE;
        memcpy(block_ptr(v, b), data + i * VFS_BLOCK_SIZE, chunk);
    }
    ino->size = (uint32_t)size;
    return VFS_OK;
}

VfsStatus vfs_write(Vfs *vfs, const char *path, const void *data, size_t size) {
    if (!vfs_ready(vfs) || !path || (size > 0 && !data)) return VFS_ERR_INVALID_ARG;
    if (size > VFS_MAX_FILE_SIZE) return VFS_ERR_FILE_TOO_BIG;
    ParsedPath pp;
    VfsStatus st = parse_path(path, &pp);
    if (st != VFS_OK) return st;
    if (pp.n == 0) return VFS_ERR_IS_DIR;

    int parent;
    st = walk_dirs(vfs, &pp, pp.n - 1, &parent);
    if (st != VFS_OK) return st;
    VfsInode *pd = &vfs->inodes[parent];
    const char *leaf = pp.names[pp.n - 1];
    int existing = dir_lookup(vfs, pd, leaf);
    int need = (int)vfs_blocks_required((uint32_t)size);

    if (existing >= 0) {
        VfsInode *ino = &vfs->inodes[existing];
        if (ino->type == VFS_TYPE_DIR) return VFS_ERR_IS_DIR;
        /* Atomico: se verifica el espacio contando los bloques que se van a reemplazar. */
        if (need > vfs_free_blocks(vfs) + inode_count_blocks(vfs, ino)) return VFS_ERR_NO_SPACE;
        inode_release_blocks(vfs, ino);
        st = fill_file(vfs, ino, (const uint8_t *)data, size);
        if (st != VFS_OK) inode_release_blocks(vfs, ino); /* inalcanzable tras la verificacion */
        return st;
    }

    int slot = find_free_inode(vfs);
    if (slot < 0) return VFS_ERR_NO_INODES;
    if (!dir_has_capacity(pd)) return VFS_ERR_NO_SPACE;
    int extra = dir_needs_block(pd) ? 1 : 0;
    if (need + extra > vfs_free_blocks(vfs)) return VFS_ERR_NO_SPACE;

    reset_inode(vfs, slot);
    VfsInode *ino = &vfs->inodes[slot];
    ino->used = true;
    ino->type = VFS_TYPE_FILE;
    ino->permissions = VFS_PERM_FILE_DEFAULT;
    snprintf(ino->owner, sizeof(ino->owner), "%s", VFS_DEFAULT_OWNER);
    st = fill_file(vfs, ino, (const uint8_t *)data, size);
    if (st == VFS_OK) st = dir_add(vfs, pd, leaf, slot);
    if (st != VFS_OK) {
        inode_release_blocks(vfs, ino);
        reset_inode(vfs, slot);
    }
    return st;
}

VfsStatus vfs_read(const Vfs *vfs, const char *path, void *out_buf, size_t max_len, size_t *out_size) {
    if (!vfs_ready(vfs) || !path || !out_size || (max_len > 0 && !out_buf)) return VFS_ERR_INVALID_ARG;
    ParsedPath pp;
    VfsStatus st = parse_path(path, &pp);
    if (st != VFS_OK) return st;
    int id;
    st = find_inode(vfs, &pp, &id);
    if (st != VFS_OK) return st;
    const VfsInode *ino = &vfs->inodes[id];
    if (ino->type == VFS_TYPE_DIR) return VFS_ERR_IS_DIR;

    *out_size = ino->size;
    if (ino->size > max_len) return VFS_ERR_BUFFER_SMALL;
    size_t nb = ((size_t)ino->size + VFS_BLOCK_SIZE - 1) / VFS_BLOCK_SIZE;
    for (size_t i = 0; i < nb; i++) {
        int b = inode_data_block(vfs, ino, i);
        if (b < 0) return VFS_ERR_CORRUPT;
        size_t chunk = ino->size - i * VFS_BLOCK_SIZE;
        if (chunk > VFS_BLOCK_SIZE) chunk = VFS_BLOCK_SIZE;
        memcpy((uint8_t *)out_buf + i * VFS_BLOCK_SIZE, block_ptr(vfs, b), chunk);
    }
    return VFS_OK;
}

VfsStatus vfs_delete(Vfs *vfs, const char *path) {
    if (!vfs_ready(vfs) || !path) return VFS_ERR_INVALID_ARG;
    ParsedPath pp;
    VfsStatus st = parse_path(path, &pp);
    if (st != VFS_OK) return st;
    if (pp.n == 0) return VFS_ERR_ROOT;

    int parent;
    st = walk_dirs(vfs, &pp, pp.n - 1, &parent);
    if (st != VFS_OK) return st;
    VfsInode *pd = &vfs->inodes[parent];
    int idx = dir_find_index(vfs, pd, pp.names[pp.n - 1]);
    if (idx < 0) return VFS_ERR_NOT_FOUND;
    int child = (int)get32(dir_entry(vfs, pd, idx) + DIRENT_NAME_BYTES);
    VfsInode *ino = &vfs->inodes[child];
    if (ino->type == VFS_TYPE_DIR && ino->size > 0) return VFS_ERR_NOT_EMPTY;

    dir_remove(vfs, pd, idx);
    inode_release_blocks(vfs, ino);
    reset_inode(vfs, child);
    return VFS_OK;
}

VfsStatus vfs_list(const Vfs *vfs, const char *path, VfsEntryInfo *out, int max_entries, int *count) {
    if (!vfs_ready(vfs) || !path || !count || max_entries < 0 || (max_entries > 0 && !out)) return VFS_ERR_INVALID_ARG;
    ParsedPath pp;
    VfsStatus st = parse_path(path, &pp);
    if (st != VFS_OK) return st;
    int id;
    st = find_inode(vfs, &pp, &id);
    if (st != VFS_OK) return st;
    const VfsInode *dir = &vfs->inodes[id];
    if (dir->type != VFS_TYPE_DIR) return VFS_ERR_NOT_DIR;

    int total = dir_entry_count(dir);
    *count = total;
    if (total > max_entries) return VFS_ERR_BUFFER_SMALL;

    for (int i = 0; i < total; i++) {
        const uint8_t *e = dir_entry(vfs, dir, i);
        const VfsInode *child = &vfs->inodes[get32(e + DIRENT_NAME_BYTES)];
        VfsEntryInfo info;
        memset(&info, 0, sizeof(info));
        memcpy(info.name, e, DIRENT_NAME_BYTES);
        info.name[VFS_NAME_MAX] = '\0';
        info.type = child->type;
        info.size = child->size;
        info.permissions = child->permissions;
        info.inode = child->id;
        snprintf(info.owner, sizeof(info.owner), "%s", child->owner);
        int j = i;
        while (j > 0 && strcmp(out[j - 1].name, info.name) > 0) {
            out[j] = out[j - 1];
            j--;
        }
        out[j] = info;
    }
    return VFS_OK;
}

/* ---------- persistencia ---------- */

VfsStatus vfs_save_image(const Vfs *vfs, const char *path) {
    if (!vfs_ready(vfs) || !path || path[0] == '\0' || strlen(path) > 4096) return VFS_ERR_INVALID_ARG;
    uint8_t *buf = calloc(1, IMG_TOTAL_BYTES);
    if (!buf) return VFS_ERR_NO_MEMORY;

    memcpy(buf, "YVFS", 4);
    put16(buf + 4, IMG_VERSION);
    put16(buf + 6, VFS_BLOCK_SIZE);
    put16(buf + 8, VFS_NUM_BLOCKS);
    put16(buf + 10, VFS_MAX_INODES);
    memcpy(buf + IMG_BITMAP_OFF, vfs->block_bitmap, BITMAP_BYTES);
    for (int i = 0; i < VFS_MAX_INODES; i++) {
        const VfsInode *ino = &vfs->inodes[i];
        uint8_t *r = buf + IMG_INODES_OFF + (size_t)i * IMG_INODE_BYTES;
        put16(r, ino->id);
        r[2] = ino->used ? 1 : 0;
        r[3] = (uint8_t)ino->type;
        put32(r + 4, ino->size);
        put16(r + 8, ino->permissions);
        memcpy(r + 10, ino->owner, VFS_OWNER_MAX);
        for (int d = 0; d < VFS_DIRECT_BLOCKS; d++) put16(r + 26 + 2 * d, (uint16_t)ino->direct[d]);
        put16(r + 50, (uint16_t)ino->indirect);
    }
    memcpy(buf + IMG_DISK_OFF, vfs->disk, DISK_BYTES);

    char tmp_path[4096 + 8];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);
    FILE *fp = fopen(tmp_path, "wb");
    if (!fp) {
        free(buf);
        return VFS_ERR_IO;
    }
    bool ok = fwrite(buf, 1, IMG_TOTAL_BYTES, fp) == IMG_TOTAL_BYTES;
    ok = (fflush(fp) == 0) && ok;
    ok = (fclose(fp) == 0) && ok;
    free(buf);
    if (!ok) {
        remove(tmp_path);
        return VFS_ERR_IO;
    }
#ifdef _WIN32
    remove(path); /* rename() no sobrescribe en Windows */
#endif
    if (rename(tmp_path, path) != 0) {
        remove(tmp_path);
        return VFS_ERR_IO;
    }
    return VFS_OK;
}

static VfsStatus parse_image(const uint8_t *buf, Vfs *tmp) {
    if (memcmp(buf, "YVFS", 4) != 0 || get16(buf + 4) != IMG_VERSION ||
        get16(buf + 6) != VFS_BLOCK_SIZE || get16(buf + 8) != VFS_NUM_BLOCKS ||
        get16(buf + 10) != VFS_MAX_INODES) return VFS_ERR_CORRUPT;

    memcpy(tmp->block_bitmap, buf + IMG_BITMAP_OFF, BITMAP_BYTES);
    for (int i = 0; i < VFS_MAX_INODES; i++) {
        reset_inode(tmp, i);
        const uint8_t *r = buf + IMG_INODES_OFF + (size_t)i * IMG_INODE_BYTES;
        if (r[2] > 1) return VFS_ERR_CORRUPT;
        if (!r[2]) continue;
        VfsInode *ino = &tmp->inodes[i];
        if (get16(r) != i || (r[3] != VFS_TYPE_FILE && r[3] != VFS_TYPE_DIR)) return VFS_ERR_CORRUPT;
        if (memchr(r + 10, '\0', VFS_OWNER_MAX) == NULL) return VFS_ERR_CORRUPT;
        ino->used = true;
        ino->type = (VfsType)r[3];
        ino->size = get32(r + 4);
        ino->permissions = get16(r + 8);
        memcpy(ino->owner, r + 10, VFS_OWNER_MAX);
        for (int d = 0; d < VFS_DIRECT_BLOCKS; d++) ino->direct[d] = (int16_t)get16(r + 26 + 2 * d);
        ino->indirect = (int16_t)get16(r + 50);
    }
    memcpy(tmp->disk, buf + IMG_DISK_OFF, DISK_BYTES);
    return VFS_OK;
}

static bool claim_block(const Vfs *v, uint8_t *seen, int *referenced, int b) {
    if (b < 0 || b >= VFS_NUM_BLOCKS || seen[b] || !bit_test(v->block_bitmap, b)) return false;
    seen[b] = 1;
    (*referenced)++;
    return true;
}

static bool valid_entry_name(const uint8_t *e) {
    if (e[0] == '\0' || e[DIRENT_NAME_BYTES - 1] != '\0') return false;
    for (const uint8_t *c = e; *c; c++) {
        if (*c < 0x20 || *c == 0x7F || *c == '/') return false;
    }
    return true;
}

/* Comprueba consistencia total: sin bloques compartidos ni fugas, arbol conexo y sin ciclos. */
static VfsStatus validate_image(const Vfs *v) {
    uint8_t seen[VFS_NUM_BLOCKS] = {0};
    int referenced = 0;

    if (!v->inodes[VFS_ROOT_INODE].used || v->inodes[VFS_ROOT_INODE].type != VFS_TYPE_DIR) return VFS_ERR_CORRUPT;

    for (int i = 0; i < VFS_MAX_INODES; i++) {
        const VfsInode *ino = &v->inodes[i];
        if (!ino->used) continue;
        if (ino->permissions > 07777) return VFS_ERR_CORRUPT;
        uint32_t max_size = ino->type == VFS_TYPE_FILE ? VFS_MAX_FILE_SIZE : VFS_DIRECT_BLOCKS * VFS_BLOCK_SIZE;
        if (ino->size > max_size) return VFS_ERR_CORRUPT;
        if (ino->type == VFS_TYPE_DIR && ino->size % VFS_DIRENT_SIZE != 0) return VFS_ERR_CORRUPT;

        uint32_t nb = (ino->size + VFS_BLOCK_SIZE - 1) / VFS_BLOCK_SIZE;
        uint32_t direct_expected = nb < VFS_DIRECT_BLOCKS ? nb : VFS_DIRECT_BLOCKS;
        for (uint32_t d = 0; d < VFS_DIRECT_BLOCKS; d++) {
            if (d < direct_expected) {
                if (!claim_block(v, seen, &referenced, ino->direct[d])) return VFS_ERR_CORRUPT;
            } else if (ino->direct[d] != VFS_NO_BLOCK) {
                return VFS_ERR_CORRUPT;
            }
        }
        if (nb > VFS_DIRECT_BLOCKS) {
            if (!claim_block(v, seen, &referenced, ino->indirect)) return VFS_ERR_CORRUPT;
            for (uint32_t k = 0; k < VFS_INDIRECT_ENTRIES; k++) {
                uint16_t e = table_get(v, ino->indirect, (int)k);
                if (k < nb - VFS_DIRECT_BLOCKS) {
                    if (!claim_block(v, seen, &referenced, e)) return VFS_ERR_CORRUPT;
                } else if (e != NO_PTR) {
                    return VFS_ERR_CORRUPT;
                }
            }
        } else if (ino->indirect != VFS_NO_BLOCK) {
            return VFS_ERR_CORRUPT;
        }
    }

    int marked = 0;
    for (int b = 0; b < VFS_NUM_BLOCKS; b++) {
        if (bit_test(v->block_bitmap, b)) marked++;
    }
    if (marked != referenced) return VFS_ERR_CORRUPT; /* bloques marcados pero huerfanos */

    int parent_refs[VFS_MAX_INODES] = {0};
    for (int i = 0; i < VFS_MAX_INODES; i++) {
        const VfsInode *dir = &v->inodes[i];
        if (!dir->used || dir->type != VFS_TYPE_DIR) continue;
        int count = dir_entry_count(dir);
        for (int j = 0; j < count; j++) {
            const uint8_t *e = dir_entry(v, dir, j);
            if (!valid_entry_name(e)) return VFS_ERR_CORRUPT;
            uint32_t child = get32(e + DIRENT_NAME_BYTES);
            if (child == VFS_ROOT_INODE || child >= VFS_MAX_INODES || !v->inodes[child].used) return VFS_ERR_CORRUPT;
            parent_refs[child]++;
            for (int k = 0; k < j; k++) {
                if (strncmp((const char *)dir_entry(v, dir, k), (const char *)e, DIRENT_NAME_BYTES) == 0) return VFS_ERR_CORRUPT;
            }
        }
    }
    for (int i = 0; i < VFS_MAX_INODES; i++) {
        if (!v->inodes[i].used) continue;
        if (parent_refs[i] != (i == VFS_ROOT_INODE ? 0 : 1)) return VFS_ERR_CORRUPT;
    }

    /* Todo inodo debe ser alcanzable desde la raiz y respetar la profundidad maxima. */
    bool visited[VFS_MAX_INODES] = {false};
    int depth[VFS_MAX_INODES] = {0};
    int queue[VFS_MAX_INODES];
    int head = 0, tail = 0;
    queue[tail++] = VFS_ROOT_INODE;
    visited[VFS_ROOT_INODE] = true;
    while (head < tail) {
        int cur = queue[head++];
        const VfsInode *dir = &v->inodes[cur];
        int count = dir_entry_count(dir);
        for (int j = 0; j < count; j++) {
            int child = (int)get32(dir_entry(v, dir, j) + DIRENT_NAME_BYTES);
            if (visited[child]) return VFS_ERR_CORRUPT;
            visited[child] = true;
            depth[child] = depth[cur] + 1;
            if (depth[child] > VFS_MAX_DEPTH) return VFS_ERR_CORRUPT;
            if (v->inodes[child].type == VFS_TYPE_DIR) queue[tail++] = child;
        }
    }
    for (int i = 0; i < VFS_MAX_INODES; i++) {
        if (v->inodes[i].used && !visited[i]) return VFS_ERR_CORRUPT;
    }
    return VFS_OK;
}

VfsStatus vfs_load_image(Vfs *vfs, const char *path) {
    if (!vfs || !path) return VFS_ERR_INVALID_ARG;
    FILE *fp = fopen(path, "rb");
    if (!fp) return errno == ENOENT ? VFS_ERR_NOT_FOUND : VFS_ERR_IO;
    uint8_t *buf = malloc(IMG_TOTAL_BYTES);
    if (!buf) {
        fclose(fp);
        return VFS_ERR_NO_MEMORY;
    }
    size_t got = fread(buf, 1, IMG_TOTAL_BYTES, fp);
    int extra = fgetc(fp);
    bool io_error = ferror(fp) != 0;
    fclose(fp);
    if (io_error) {
        free(buf);
        return VFS_ERR_IO;
    }
    if (got != IMG_TOTAL_BYTES || extra != EOF) {
        free(buf);
        return VFS_ERR_CORRUPT;
    }

    Vfs tmp;
    memset(&tmp, 0, sizeof(tmp));
    tmp.disk = malloc(DISK_BYTES);
    if (!tmp.disk) {
        free(buf);
        return VFS_ERR_NO_MEMORY;
    }
    VfsStatus st = parse_image(buf, &tmp);
    free(buf);
    if (st == VFS_OK) st = validate_image(&tmp);
    if (st != VFS_OK) {
        free(tmp.disk);
        return st;
    }
    free(vfs->disk);
    *vfs = tmp;
    return VFS_OK;
}
