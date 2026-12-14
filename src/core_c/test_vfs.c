#include "vfs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FALLO %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            exit(1);                                                             \
        }                                                                        \
    } while (0)

#define IMG_PATH "/tmp/yacheos_vfs_unit_test.img"

static Vfs fresh(void) {
    Vfs v;
    CHECK(vfs_init(&v) == VFS_OK);
    return v;
}

static int free_blocks(const Vfs *v) {
    VfsUsage u;
    CHECK(vfs_usage(v, &u) == VFS_OK);
    CHECK(u.used_blocks + u.free_blocks == u.total_blocks);
    return u.free_blocks;
}

static void fill_pattern(uint8_t *buf, size_t n, unsigned seed) {
    for (size_t i = 0; i < n; i++) buf[i] = (uint8_t)((i * 31u + seed + (i >> 8)) & 0xFF);
}

static void expect_content(const Vfs *v, const char *path, const uint8_t *want, size_t n) {
    uint8_t *got = malloc(n ? n : 1);
    size_t size = 0;
    CHECK(got != NULL);
    CHECK(vfs_read(v, path, got, n, &size) == VFS_OK);
    CHECK(size == n);
    CHECK(n == 0 || memcmp(got, want, n) == 0);
    free(got);
}

static void test_init(void) {
    Vfs v = fresh();
    VfsUsage u;
    CHECK(vfs_usage(&v, &u) == VFS_OK);
    CHECK(u.block_size == 1024 && u.total_blocks == 256 && u.free_blocks == 256 && u.used_blocks == 0);
    CHECK(u.total_inodes == 64 && u.used_inodes == 1 && u.free_inodes == 63 && u.max_file_size == 65536);
    VfsEntryInfo list[4];
    int count = -1;
    CHECK(vfs_list(&v, "/", list, 4, &count) == VFS_OK && count == 0);
    CHECK(v.inodes[0].type == VFS_TYPE_DIR && v.inodes[0].permissions == 0755);
    CHECK(strcmp(v.inodes[0].owner, "root") == 0);
    CHECK(vfs_blocks_required(65536) == 65 && vfs_blocks_required(0) == 0);
    CHECK(vfs_blocks_required(12 * 1024) == 12 && vfs_blocks_required(12 * 1024 + 1) == 14);
    vfs_destroy(&v);
}

static void test_file_64k_roundtrip_and_no_leaks(void) {
    Vfs v = fresh();
    const int initial_free = free_blocks(&v);
    uint8_t *data = malloc(VFS_MAX_FILE_SIZE);
    uint8_t *back = calloc(1, VFS_MAX_FILE_SIZE + 16);
    CHECK(data && back);
    fill_pattern(data, VFS_MAX_FILE_SIZE, 7);

    CHECK(vfs_write(&v, "/grande.bin", data, VFS_MAX_FILE_SIZE) == VFS_OK);
    /* 64 bloques de datos + 1 indirecto + 1 bloque de entradas del directorio raiz */
    CHECK(free_blocks(&v) == initial_free - 66);

    size_t size = 0;
    CHECK(vfs_read(&v, "/grande.bin", back, VFS_MAX_FILE_SIZE, &size) == VFS_OK);
    CHECK(size == VFS_MAX_FILE_SIZE);
    CHECK(memcmp(back, data, VFS_MAX_FILE_SIZE) == 0);

    /* Buffer insuficiente: error claro y tamano real informado */
    uint8_t small[100];
    CHECK(vfs_read(&v, "/grande.bin", small, sizeof(small), &size) == VFS_ERR_BUFFER_SMALL);
    CHECK(size == VFS_MAX_FILE_SIZE);

    VfsEntryInfo e[2];
    int count = 0;
    CHECK(vfs_list(&v, "/", e, 2, &count) == VFS_OK && count == 1);
    CHECK(strcmp(e[0].name, "grande.bin") == 0 && e[0].type == VFS_TYPE_FILE && e[0].size == 65536);
    CHECK(e[0].permissions == 0644 && strcmp(e[0].owner, "root") == 0);

    CHECK(vfs_delete(&v, "/grande.bin") == VFS_OK);
    CHECK(free_blocks(&v) == initial_free); /* 0 fugas de bloques */
    CHECK(vfs_read(&v, "/grande.bin", back, VFS_MAX_FILE_SIZE, &size) == VFS_ERR_NOT_FOUND);
    for (int b = 0; b < VFS_NUM_BLOCKS / 8; b++) CHECK(v.block_bitmap[b] == 0);
    for (size_t i = 0; i < (size_t)VFS_NUM_BLOCKS * VFS_BLOCK_SIZE; i++) CHECK(v.disk[i] == 0);

    free(data);
    free(back);
    vfs_destroy(&v);
}

static void test_nested_directories(void) {
    Vfs v = fresh();
    const int initial_free = free_blocks(&v);
    const char *text = "Ceviche: pescado, limon, cebolla, aji.";

    CHECK(vfs_write(&v, "/cocina/recetas/ceviche.txt", text, strlen(text)) == VFS_ERR_NOT_FOUND);
    CHECK(vfs_mkdir(&v, "/cocina/recetas") == VFS_ERR_NOT_FOUND); /* el padre debe existir */
    CHECK(vfs_mkdir(&v, "/cocina") == VFS_OK);
    CHECK(vfs_mkdir(&v, "/cocina/recetas") == VFS_OK);
    CHECK(vfs_mkdir(&v, "/cocina/recetas") == VFS_ERR_EXISTS);
    CHECK(vfs_mkdir(&v, "/") == VFS_ERR_EXISTS);
    CHECK(vfs_write(&v, "/cocina/recetas/ceviche.txt", text, strlen(text)) == VFS_OK);
    expect_content(&v, "/cocina/recetas/ceviche.txt", (const uint8_t *)text, strlen(text));
    expect_content(&v, "//cocina//recetas/ceviche.txt", (const uint8_t *)text, strlen(text)); /* normaliza */

    CHECK(vfs_mkdir(&v, "/cocina/recetas/ceviche.txt/x") == VFS_ERR_NOT_DIR);
    CHECK(vfs_write(&v, "/cocina/recetas/ceviche.txt/x", "a", 1) == VFS_ERR_NOT_DIR);
    CHECK(vfs_mkdir(&v, "/cocina/recetas/ceviche.txt") == VFS_ERR_EXISTS);

    VfsEntryInfo e[8];
    int count = 0;
    CHECK(vfs_mkdir(&v, "/cocina/bebidas") == VFS_OK);
    CHECK(vfs_list(&v, "/cocina", e, 8, &count) == VFS_OK && count == 2);
    CHECK(strcmp(e[0].name, "bebidas") == 0 && strcmp(e[1].name, "recetas") == 0); /* orden alfabetico */
    CHECK(e[0].type == VFS_TYPE_DIR && e[0].permissions == 0755);
    CHECK(vfs_list(&v, "/cocina/recetas", e, 8, &count) == VFS_OK && count == 1);
    CHECK(e[0].size == strlen(text) && e[0].inode != 0);
    CHECK(vfs_list(&v, "/cocina/recetas", e, 0, &count) == VFS_ERR_BUFFER_SMALL && count == 1);
    CHECK(vfs_list(&v, "/cocina/recetas/ceviche.txt", e, 8, &count) == VFS_ERR_NOT_DIR);
    CHECK(vfs_list(&v, "/nada", e, 8, &count) == VFS_ERR_NOT_FOUND);

    CHECK(vfs_delete(&v, "/cocina/recetas") == VFS_ERR_NOT_EMPTY);
    CHECK(vfs_delete(&v, "/cocina") == VFS_ERR_NOT_EMPTY);
    CHECK(vfs_delete(&v, "/") == VFS_ERR_ROOT);
    CHECK(vfs_delete(&v, "/cocina/recetas/ceviche.txt") == VFS_OK);
    CHECK(vfs_delete(&v, "/cocina/recetas") == VFS_OK);
    CHECK(vfs_delete(&v, "/cocina/bebidas") == VFS_OK);
    CHECK(vfs_delete(&v, "/cocina") == VFS_OK);
    CHECK(vfs_delete(&v, "/cocina") == VFS_ERR_NOT_FOUND);
    CHECK(free_blocks(&v) == initial_free);
    VfsUsage u;
    CHECK(vfs_usage(&v, &u) == VFS_OK && u.used_inodes == 1);
    vfs_destroy(&v);
}

static void test_overwrite_shrink_and_grow(void) {
    Vfs v = fresh();
    const int initial_free = free_blocks(&v);
    uint8_t *buf = malloc(VFS_MAX_FILE_SIZE);
    CHECK(buf != NULL);

    fill_pattern(buf, 5000, 1);
    CHECK(vfs_write(&v, "/f.dat", buf, 5000) == VFS_OK);
    VfsEntryInfo e[1];
    int count = 0;
    CHECK(vfs_list(&v, "/", e, 1, &count) == VFS_OK);
    const uint16_t inode = e[0].inode;
    CHECK(free_blocks(&v) == initial_free - 5 - 1); /* 5 datos + bloque del directorio */

    fill_pattern(buf, 100, 2); /* reducir */
    CHECK(vfs_write(&v, "/f.dat", buf, 100) == VFS_OK);
    CHECK(free_blocks(&v) == initial_free - 1 - 1);
    expect_content(&v, "/f.dat", buf, 100);

    fill_pattern(buf, 30000, 3); /* aumentar usando el bloque indirecto */
    CHECK(vfs_write(&v, "/f.dat", buf, 30000) == VFS_OK);
    CHECK(free_blocks(&v) == initial_free - (int)vfs_blocks_required(30000) - 1);
    expect_content(&v, "/f.dat", buf, 30000);

    fill_pattern(buf, 2048, 4); /* volver a reducir: el indirecto se libera */
    CHECK(vfs_write(&v, "/f.dat", buf, 2048) == VFS_OK);
    CHECK(free_blocks(&v) == initial_free - 2 - 1);
    expect_content(&v, "/f.dat", buf, 2048);

    CHECK(vfs_write(&v, "/f.dat", "", 0) == VFS_OK); /* archivo vacio */
    CHECK(free_blocks(&v) == initial_free - 1);
    expect_content(&v, "/f.dat", buf, 0);

    CHECK(vfs_list(&v, "/", e, 1, &count) == VFS_OK && e[0].inode == inode && e[0].size == 0);
    CHECK(vfs_delete(&v, "/f.dat") == VFS_OK);
    CHECK(free_blocks(&v) == initial_free);
    free(buf);
    vfs_destroy(&v);
}

static void test_size_limit_and_space(void) {
    Vfs v = fresh();
    const int initial_free = free_blocks(&v);
    uint8_t *big = malloc(VFS_MAX_FILE_SIZE + 1);
    uint8_t *back = malloc(VFS_MAX_FILE_SIZE + 1);
    CHECK(big && back);
    fill_pattern(big, VFS_MAX_FILE_SIZE + 1, 9);

    /* > 64 KB se rechaza sin crear nada */
    CHECK(vfs_write(&v, "/x", big, VFS_MAX_FILE_SIZE + 1) == VFS_ERR_FILE_TOO_BIG);
    CHECK(free_blocks(&v) == initial_free);
    VfsEntryInfo e[8];
    int count = -1;
    CHECK(vfs_list(&v, "/", e, 8, &count) == VFS_OK && count == 0);

    /* Sobrescribir con tamano excesivo conserva el contenido anterior */
    CHECK(vfs_write(&v, "/x", big, 3000) == VFS_OK);
    CHECK(vfs_write(&v, "/x", big, VFS_MAX_FILE_SIZE + 1) == VFS_ERR_FILE_TOO_BIG);
    expect_content(&v, "/x", big, 3000);
    CHECK(vfs_delete(&v, "/x") == VFS_OK);

    /* Disco casi lleno: 3 archivos de 64 KB (195 bloques) + 1 de directorio raiz = 196 */
    CHECK(vfs_write(&v, "/a", big, VFS_MAX_FILE_SIZE) == VFS_OK);
    CHECK(vfs_write(&v, "/b", big, VFS_MAX_FILE_SIZE) == VFS_OK);
    CHECK(vfs_write(&v, "/c", big, VFS_MAX_FILE_SIZE) == VFS_OK);
    CHECK(free_blocks(&v) == 60);
    CHECK(vfs_write(&v, "/d", big, VFS_MAX_FILE_SIZE) == VFS_ERR_NO_SPACE); /* necesita 65 */
    CHECK(free_blocks(&v) == 60);
    CHECK(vfs_list(&v, "/", e, 8, &count) == VFS_OK && count == 3); /* no quedo un /d a medias */

    CHECK(vfs_write(&v, "/d", big, 50 * 1024) == VFS_OK); /* 50 + 1 indirecto = 51 */
    CHECK(free_blocks(&v) == 9);
    /* Crecer /d a 64 KB necesita 65 con 9 libres + 51 propios = 60: falla y no altera /d */
    CHECK(vfs_write(&v, "/d", big, VFS_MAX_FILE_SIZE) == VFS_ERR_NO_SPACE);
    CHECK(free_blocks(&v) == 9);
    expect_content(&v, "/d", big, 50 * 1024);
    CHECK(vfs_mkdir(&v, "/dir") == VFS_OK); /* un directorio vacio no consume bloques */
    CHECK(free_blocks(&v) == 9);

    CHECK(vfs_delete(&v, "/a") == VFS_OK && vfs_delete(&v, "/b") == VFS_OK && vfs_delete(&v, "/c") == VFS_OK);
    CHECK(vfs_delete(&v, "/d") == VFS_OK && vfs_delete(&v, "/dir") == VFS_OK);
    CHECK(free_blocks(&v) == initial_free);
    free(big);
    free(back);
    vfs_destroy(&v);
}

static void test_inode_exhaustion(void) {
    Vfs v = fresh();
    const int initial_free = free_blocks(&v);
    char path[32];
    for (int i = 0; i < VFS_MAX_INODES - 1; i++) {
        snprintf(path, sizeof(path), "/d%02d", i);
        CHECK(vfs_mkdir(&v, path) == VFS_OK);
    }
    CHECK(vfs_mkdir(&v, "/extra") == VFS_ERR_NO_INODES);
    CHECK(vfs_write(&v, "/extra.txt", "x", 1) == VFS_ERR_NO_INODES);
    VfsEntryInfo e[VFS_MAX_INODES];
    int count = 0;
    CHECK(vfs_list(&v, "/", e, VFS_MAX_INODES, &count) == VFS_OK && count == 63);
    for (int i = 1; i < count; i++) CHECK(strcmp(e[i - 1].name, e[i].name) < 0);
    CHECK(free_blocks(&v) == initial_free - 2); /* 63 entradas ocupan 2 bloques de directorio */
    for (int i = 0; i < VFS_MAX_INODES - 1; i += 2) {
        snprintf(path, sizeof(path), "/d%02d", i);
        CHECK(vfs_delete(&v, path) == VFS_OK);
    }
    for (int i = 1; i < VFS_MAX_INODES - 1; i += 2) {
        snprintf(path, sizeof(path), "/d%02d", i);
        CHECK(vfs_delete(&v, path) == VFS_OK);
    }
    CHECK(free_blocks(&v) == initial_free);
    vfs_destroy(&v);
}

static void test_invalid_arguments(void) {
    Vfs v = fresh();
    uint8_t buf[8];
    size_t size;
    VfsEntryInfo e[2];
    int count;
    CHECK(vfs_mkdir(&v, "relativa") == VFS_ERR_INVALID_PATH);
    CHECK(vfs_mkdir(&v, "") == VFS_ERR_INVALID_PATH);
    CHECK(vfs_mkdir(&v, "/a/../b") == VFS_ERR_INVALID_PATH);
    CHECK(vfs_mkdir(&v, "/./a") == VFS_ERR_INVALID_PATH);
    CHECK(vfs_mkdir(&v, "/abcdefghijklmnopqrstuvwxyz12") == VFS_ERR_NAME_TOO_LONG); /* 28 */
    CHECK(vfs_mkdir(&v, "/abcdefghijklmnopqrstuvwxyz1") == VFS_OK);                 /* 27 */
    CHECK(vfs_mkdir(&v, "/con\ncontrol") == VFS_ERR_INVALID_PATH);
    CHECK(vfs_mkdir(&v, NULL) == VFS_ERR_INVALID_ARG);
    CHECK(vfs_write(&v, "/", "a", 1) == VFS_ERR_IS_DIR);
    CHECK(vfs_write(&v, "/abcdefghijklmnopqrstuvwxyz1", "a", 1) == VFS_ERR_IS_DIR);
    CHECK(vfs_write(&v, "/n", NULL, 1) == VFS_ERR_INVALID_ARG);
    CHECK(vfs_read(&v, "/abcdefghijklmnopqrstuvwxyz1", buf, 8, &size) == VFS_ERR_IS_DIR);
    CHECK(vfs_read(&v, "/", buf, 8, &size) == VFS_ERR_IS_DIR);
    CHECK(vfs_read(&v, "/no", buf, 8, &size) == VFS_ERR_NOT_FOUND);
    CHECK(vfs_read(&v, "/no", buf, 8, NULL) == VFS_ERR_INVALID_ARG);
    CHECK(vfs_delete(&v, "/no") == VFS_ERR_NOT_FOUND);
    CHECK(vfs_list(&v, "/", e, 2, NULL) == VFS_ERR_INVALID_ARG);
    CHECK(vfs_list(&v, "/", e, 2, &count) == VFS_OK && count == 1);
    CHECK(vfs_mkdir(NULL, "/x") == VFS_ERR_INVALID_ARG);
    CHECK(vfs_save_image(&v, "") == VFS_ERR_INVALID_ARG);
    CHECK(strlen(vfs_strerror(VFS_ERR_FILE_TOO_BIG)) > 0 && strcmp(vfs_status_name(VFS_ERR_NO_SPACE), "NO_SPACE") == 0);
    vfs_destroy(&v);
}

static uint8_t *slurp(const char *path, size_t *n) {
    FILE *fp = fopen(path, "rb");
    CHECK(fp != NULL);
    CHECK(fseek(fp, 0, SEEK_END) == 0);
    long len = ftell(fp);
    CHECK(len > 0);
    rewind(fp);
    uint8_t *buf = malloc((size_t)len);
    CHECK(buf && fread(buf, 1, (size_t)len, fp) == (size_t)len);
    fclose(fp);
    *n = (size_t)len;
    return buf;
}

static void spit(const char *path, const uint8_t *buf, size_t n) {
    FILE *fp = fopen(path, "wb");
    CHECK(fp && fwrite(buf, 1, n, fp) == n);
    CHECK(fclose(fp) == 0);
}

static void test_image_persistence(void) {
    Vfs v = fresh();
    uint8_t *big = malloc(VFS_MAX_FILE_SIZE);
    CHECK(big != NULL);
    fill_pattern(big, VFS_MAX_FILE_SIZE, 11);
    const char *text = "persistente";
    CHECK(vfs_mkdir(&v, "/cocina") == VFS_OK);
    CHECK(vfs_mkdir(&v, "/cocina/recetas") == VFS_OK);
    CHECK(vfs_write(&v, "/cocina/recetas/ceviche.txt", text, strlen(text)) == VFS_OK);
    CHECK(vfs_write(&v, "/grande.bin", big, VFS_MAX_FILE_SIZE) == VFS_OK);
    CHECK(vfs_write(&v, "/vacio", "", 0) == VFS_OK);
    CHECK(vfs_save_image(&v, IMG_PATH) == VFS_OK);

    Vfs w = fresh();
    CHECK(vfs_write(&w, "/basura", "x", 1) == VFS_OK); /* se reemplaza al cargar */
    CHECK(vfs_load_image(&w, IMG_PATH) == VFS_OK);
    expect_content(&w, "/cocina/recetas/ceviche.txt", (const uint8_t *)text, strlen(text));
    expect_content(&w, "/grande.bin", big, VFS_MAX_FILE_SIZE);
    expect_content(&w, "/vacio", big, 0);
    size_t n;
    uint8_t tmp[4];
    CHECK(vfs_read(&w, "/basura", tmp, 4, &n) == VFS_ERR_NOT_FOUND);
    CHECK(memcmp(v.block_bitmap, w.block_bitmap, sizeof(v.block_bitmap)) == 0);
    CHECK(memcmp(v.disk, w.disk, (size_t)VFS_NUM_BLOCKS * VFS_BLOCK_SIZE) == 0);
    CHECK(free_blocks(&v) == free_blocks(&w));
    VfsEntryInfo a[4], b[4];
    int ca, cb;
    CHECK(vfs_list(&v, "/", a, 4, &ca) == VFS_OK && vfs_list(&w, "/", b, 4, &cb) == VFS_OK && ca == cb);
    for (int i = 0; i < ca; i++) {
        CHECK(strcmp(a[i].name, b[i].name) == 0 && a[i].inode == b[i].inode && a[i].size == b[i].size);
        CHECK(a[i].permissions == b[i].permissions && a[i].type == b[i].type);
    }
    /* El VFS cargado sigue siendo operativo */
    CHECK(vfs_delete(&w, "/grande.bin") == VFS_OK);
    CHECK(vfs_write(&w, "/nuevo", text, strlen(text)) == VFS_OK);

    /* Imagenes invalidas: se rechazan y el VFS destino no cambia */
    size_t len;
    uint8_t *img = slurp(IMG_PATH, &len);
    const char *bad = IMG_PATH ".bad";
    const int before = free_blocks(&w);

    CHECK(vfs_load_image(&w, "/tmp/yacheos_vfs_no_existe.img") == VFS_ERR_NOT_FOUND);

    spit(bad, img, len - 1); /* truncada */
    CHECK(vfs_load_image(&w, bad) == VFS_ERR_CORRUPT);

    uint8_t *mut = malloc(len + 1);
    CHECK(mut != NULL);
    memcpy(mut, img, len);
    mut[len] = 0; /* bytes sobrantes */
    spit(bad, mut, len + 1);
    CHECK(vfs_load_image(&w, bad) == VFS_ERR_CORRUPT);

    memcpy(mut, img, len);
    mut[0] = 'X'; /* magia */
    spit(bad, mut, len);
    CHECK(vfs_load_image(&w, bad) == VFS_ERR_CORRUPT);

    memcpy(mut, img, len);
    mut[12] ^= 0x80; /* bitmap: bloque 7 marcado sin dueno (fuga) o libre con dueno */
    spit(bad, mut, len);
    CHECK(vfs_load_image(&w, bad) == VFS_ERR_CORRUPT);

    memcpy(mut, img, len);
    mut[12 + 32 + 52 * 1 + 3] = 9; /* tipo de inodo invalido */
    spit(bad, mut, len);
    CHECK(vfs_load_image(&w, bad) == VFS_ERR_CORRUPT);

    memcpy(mut, img, len);
    /* inodo 2 (recetas) y 1 (cocina): hacer que el inodo 1 apunte al bloque directo del inodo 0 */
    memcpy(mut + 12 + 32 + 52 * 1 + 26, mut + 12 + 32 + 52 * 0 + 26, 2);
    spit(bad, mut, len);
    CHECK(vfs_load_image(&w, bad) == VFS_ERR_CORRUPT); /* bloque compartido */

    CHECK(free_blocks(&w) == before);
    expect_content(&w, "/nuevo", (const uint8_t *)text, strlen(text));

    remove(bad);
    remove(IMG_PATH);
    free(mut);
    free(img);
    free(big);
    vfs_destroy(&v);
    vfs_destroy(&w);
}

int main(void) {
    test_init();
    test_file_64k_roundtrip_and_no_leaks();
    test_nested_directories();
    test_overwrite_shrink_and_grow();
    test_size_limit_and_space();
    test_inode_exhaustion();
    test_invalid_arguments();
    test_image_persistence();
    puts("vfs (64KB roundtrip, 0 fugas de bloques, anidados, limites, imagen): OK");
    return 0;
}
