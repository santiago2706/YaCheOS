/*
 * vfs_cli: interfaz de linea de comandos del VFS de YaCheOS.
 *
 *   vfs_cli --image <imagen> <init|ls|mkdir|write|cat|rm|stat> [args]
 *
 * Exito: JSON por stdout, codigo 0.
 * Error: JSON por stderr ({"ok": false, ...}); codigo 1 si falla la operacion
 *        del VFS y 2 si hay un error de uso, de E/S o de imagen.
 */
#include "vfs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EXIT_VFS_ERROR 1
#define EXIT_USAGE_ERROR 2

static const char *g_command = "";

/* ---------- JSON ---------- */

/* Longitud de la secuencia UTF-8 valida en s (>= 1), o 0 si es invalida. */
static int utf8_seq_len(const unsigned char *s, size_t n) {
    unsigned char c = s[0];
    if (c < 0x80) return 1;
    if (c >= 0xC2 && c <= 0xDF) return (n >= 2 && (s[1] & 0xC0) == 0x80) ? 2 : 0;
    if (c >= 0xE0 && c <= 0xEF) {
        if (n < 3 || (s[1] & 0xC0) != 0x80 || (s[2] & 0xC0) != 0x80) return 0;
        if (c == 0xE0 && s[1] < 0xA0) return 0;
        if (c == 0xED && s[1] >= 0xA0) return 0;
        return 3;
    }
    if (c >= 0xF0 && c <= 0xF4) {
        if (n < 4 || (s[1] & 0xC0) != 0x80 || (s[2] & 0xC0) != 0x80 || (s[3] & 0xC0) != 0x80) return 0;
        if (c == 0xF0 && s[1] < 0x90) return 0;
        if (c == 0xF4 && s[1] >= 0x90) return 0;
        return 4;
    }
    return 0;
}

static int utf8_valid(const unsigned char *s, size_t n) {
    for (size_t i = 0; i < n;) {
        int len = utf8_seq_len(s + i, n - i);
        if (len == 0) return 0;
        i += (size_t)len;
    }
    return 1;
}

/* Cadena JSON valida siempre: los bytes UTF-8 invalidos se emiten como U+FFFD. */
static void json_string(FILE *fp, const unsigned char *s, size_t n) {
    fputc('"', fp);
    for (size_t i = 0; i < n; i++) {
        unsigned char c = s[i];
        switch (c) {
            case '"': fputs("\\\"", fp); continue;
            case '\\': fputs("\\\\", fp); continue;
            case '\n': fputs("\\n", fp); continue;
            case '\r': fputs("\\r", fp); continue;
            case '\t': fputs("\\t", fp); continue;
            case '\b': fputs("\\b", fp); continue;
            case '\f': fputs("\\f", fp); continue;
            default: break;
        }
        if (c < 0x20) {
            fprintf(fp, "\\u%04x", c);
        } else if (c < 0x80) {
            fputc(c, fp);
        } else {
            int len = utf8_seq_len(s + i, n - i);
            if (len > 0) {
                fwrite(s + i, 1, (size_t)len, fp);
                i += (size_t)len - 1;
            } else {
                fputs("\\ufffd", fp);
            }
        }
    }
    fputc('"', fp);
}

static void json_cstr(FILE *fp, const char *s) {
    json_string(fp, (const unsigned char *)s, strlen(s));
}

static void print_base64(FILE *fp, const unsigned char *s, size_t n) {
    static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = (unsigned)s[i] << 16;
        if (i + 1 < n) v |= (unsigned)s[i + 1] << 8;
        if (i + 2 < n) v |= s[i + 2];
        fputc(tbl[(v >> 18) & 63], fp);
        fputc(tbl[(v >> 12) & 63], fp);
        fputc(i + 1 < n ? tbl[(v >> 6) & 63] : '=', fp);
        fputc(i + 2 < n ? tbl[v & 63] : '=', fp);
    }
}

static const char *type_name(VfsType t) { return t == VFS_TYPE_DIR ? "dir" : "file"; }

/* ---------- errores ---------- */

static int fail_message(int exit_code, const char *code, const char *message) {
    fputs("{\"ok\": false, \"command\": ", stderr);
    json_cstr(stderr, g_command);
    fputs(", \"error\": ", stderr);
    json_cstr(stderr, code);
    fputs(", \"message\": ", stderr);
    json_cstr(stderr, message);
    fputs("}\n", stderr);
    return exit_code;
}

static int fail_status(int exit_code, VfsStatus st) {
    return fail_message(exit_code, vfs_status_name(st), vfs_strerror(st));
}

static int usage_error(const char *message) {
    return fail_message(EXIT_USAGE_ERROR, "USAGE",
                        message);
}

/* ---------- salida de comandos ---------- */

static void print_head(const char *image) {
    fputs("{\"ok\": true, \"command\": ", stdout);
    json_cstr(stdout, g_command);
    fputs(", \"image\": ", stdout);
    json_cstr(stdout, image);
}

static void print_usage_json(const VfsUsage *u) {
    printf("{\"block_size\": %d, \"total_blocks\": %d, \"used_blocks\": %d, \"free_blocks\": %d, "
           "\"total_inodes\": %d, \"used_inodes\": %d, \"free_inodes\": %d, \"max_file_size\": %d}",
           u->block_size, u->total_blocks, u->used_blocks, u->free_blocks,
           u->total_inodes, u->used_inodes, u->free_inodes, u->max_file_size);
}

/* Lee un archivo local hasta VFS_MAX_FILE_SIZE + 1 bytes (basta para detectar exceso). */
static int read_local_file(const char *path, unsigned char **out, size_t *len) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    unsigned char *buf = malloc((size_t)VFS_MAX_FILE_SIZE + 1);
    if (!buf) {
        fclose(fp);
        return -1;
    }
    *len = fread(buf, 1, (size_t)VFS_MAX_FILE_SIZE + 1, fp);
    int err = ferror(fp);
    fclose(fp);
    if (err) {
        free(buf);
        return -1;
    }
    *out = buf;
    return 0;
}

static int run(const char *image, const char *cmd, const char *arg, const char *content, const char *local_file) {
    Vfs vfs;
    memset(&vfs, 0, sizeof(vfs));
    VfsStatus st;
    bool mutates = false;

    if (strcmp(cmd, "init") == 0) {
        st = vfs_init(&vfs);
        if (st != VFS_OK) return fail_status(EXIT_USAGE_ERROR, st);
        mutates = true;
    } else {
        st = vfs_load_image(&vfs, image);
        if (st == VFS_ERR_NOT_FOUND) {
            /* Primera vez: se crea e inicializa la imagen. */
            st = vfs_init(&vfs);
            if (st == VFS_OK) st = vfs_save_image(&vfs, image);
        }
        if (st != VFS_OK) {
            vfs_destroy(&vfs);
            return fail_status(EXIT_USAGE_ERROR, st);
        }
    }

    int rc = 0;
    size_t bytes_written = 0;
    if (strcmp(cmd, "mkdir") == 0) {
        st = vfs_mkdir(&vfs, arg);
        mutates = true;
    } else if (strcmp(cmd, "rm") == 0) {
        st = vfs_delete(&vfs, arg);
        mutates = true;
    } else if (strcmp(cmd, "write") == 0) {
        mutates = true;
        if (local_file) {
            unsigned char *local = NULL;
            if (read_local_file(local_file, &local, &bytes_written) != 0) {
                vfs_destroy(&vfs);
                return fail_message(EXIT_USAGE_ERROR, "IO_ERROR", "no se pudo leer el archivo local indicado en --file");
            }
            st = vfs_write(&vfs, arg, local, bytes_written);
            free(local);
        } else {
            bytes_written = strlen(content);
            st = vfs_write(&vfs, arg, content, bytes_written);
        }
    }

    /* Una operacion de escritura fallida no toca la imagen. */
    if (mutates && strcmp(cmd, "init") != 0 && st != VFS_OK) {
        vfs_destroy(&vfs);
        return fail_status(EXIT_VFS_ERROR, st);
    }

    /* Se persiste antes de imprimir: un JSON de exito implica imagen guardada. */
    if (mutates) {
        st = vfs_save_image(&vfs, image);
        if (st != VFS_OK) {
            vfs_destroy(&vfs);
            return fail_status(EXIT_USAGE_ERROR, st);
        }
    }

    if (strcmp(cmd, "init") == 0) {
        VfsUsage u;
        vfs_usage(&vfs, &u);
        print_head(image);
        fputs(", \"usage\": ", stdout);
        print_usage_json(&u);
        fputs("}\n", stdout);
    } else if (strcmp(cmd, "mkdir") == 0 || strcmp(cmd, "rm") == 0) {
        print_head(image);
        fputs(", \"path\": ", stdout);
        json_cstr(stdout, arg);
        fputs("}\n", stdout);
    } else if (strcmp(cmd, "write") == 0) {
        print_head(image);
        fputs(", \"path\": ", stdout);
        json_cstr(stdout, arg);
        printf(", \"bytes_written\": %zu}\n", bytes_written);
    } else if (strcmp(cmd, "ls") == 0) {
        VfsEntryInfo entries[VFS_MAX_INODES];
        int count = 0;
        st = vfs_list(&vfs, arg, entries, VFS_MAX_INODES, &count);
        if (st != VFS_OK) {
            rc = fail_status(EXIT_VFS_ERROR, st);
        } else {
            print_head(image);
            fputs(", \"path\": ", stdout);
            json_cstr(stdout, arg);
            printf(", \"count\": %d, \"entries\": [", count);
            for (int i = 0; i < count; i++) {
                const VfsEntryInfo *e = &entries[i];
                printf("%s{\"name\": ", i ? ", " : "");
                json_cstr(stdout, e->name);
                printf(", \"type\": \"%s\", \"size\": %u, \"permissions\": \"%04o\", \"inode\": %u, \"owner\": ",
                       type_name(e->type), (unsigned)e->size, (unsigned)e->permissions, (unsigned)e->inode);
                json_cstr(stdout, e->owner);
                fputc('}', stdout);
            }
            fputs("]}\n", stdout);
        }
    } else if (strcmp(cmd, "cat") == 0) {
        unsigned char *buf = malloc((size_t)VFS_MAX_FILE_SIZE);
        if (!buf) {
            rc = fail_status(EXIT_USAGE_ERROR, VFS_ERR_NO_MEMORY);
        } else {
            size_t size = 0;
            st = vfs_read(&vfs, arg, buf, VFS_MAX_FILE_SIZE, &size);
            if (st != VFS_OK) {
                rc = fail_status(EXIT_VFS_ERROR, st);
            } else {
                print_head(image);
                fputs(", \"path\": ", stdout);
                json_cstr(stdout, arg);
                printf(", \"size\": %zu, ", size);
                if (utf8_valid(buf, size)) {
                    fputs("\"encoding\": \"utf-8\", \"content\": ", stdout);
                    json_string(stdout, buf, size);
                } else {
                    fputs("\"encoding\": \"base64\", \"content\": \"", stdout);
                    print_base64(stdout, buf, size);
                    fputc('"', stdout);
                }
                fputs("}\n", stdout);
            }
            free(buf);
        }
    } else if (strcmp(cmd, "stat") == 0) {
        VfsUsage u;
        vfs_usage(&vfs, &u);
        print_head(image);
        fputs(", \"usage\": ", stdout);
        print_usage_json(&u);
        fputs(", \"bitmap_hex\": \"", stdout);
        for (size_t i = 0; i < sizeof(vfs.block_bitmap); i++) printf("%02x", vfs.block_bitmap[i]);
        fputs("\"}\n", stdout);
    }

    vfs_destroy(&vfs);
    return rc;
}

int main(int argc, char *argv[]) {
    const char *image = NULL, *content = NULL, *local_file = NULL;
    const char *positional[3];
    int npos = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--image") == 0 || strcmp(argv[i], "--content") == 0 || strcmp(argv[i], "--file") == 0) {
            if (i + 1 >= argc) return usage_error("falta el valor de una opcion");
            const char *value = argv[i + 1];
            if (strcmp(argv[i], "--image") == 0) image = value;
            else if (strcmp(argv[i], "--content") == 0) content = value;
            else local_file = value;
            i++;
        } else if (strncmp(argv[i], "--", 2) == 0) {
            return usage_error("opcion desconocida");
        } else if (npos < 3) {
            positional[npos++] = argv[i];
        } else {
            return usage_error("demasiados argumentos");
        }
    }

    if (npos == 0) {
        return usage_error("uso: vfs_cli --image <imagen> <init|ls|mkdir|write|cat|rm|stat> [ruta] "
                           "[--content <texto> | --file <ruta_local>]");
    }
    const char *cmd = positional[0];
    g_command = cmd;
    if (!image || image[0] == '\0') return usage_error("falta --image <ruta_imagen>");

    int expected_args;
    if (strcmp(cmd, "init") == 0 || strcmp(cmd, "stat") == 0) expected_args = 0;
    else if (strcmp(cmd, "ls") == 0) expected_args = -1; /* 0 o 1 */
    else if (strcmp(cmd, "mkdir") == 0 || strcmp(cmd, "write") == 0 ||
             strcmp(cmd, "cat") == 0 || strcmp(cmd, "rm") == 0) expected_args = 1;
    else return usage_error("subcomando desconocido (init, ls, mkdir, write, cat, rm, stat)");

    int given = npos - 1;
    if (expected_args == -1 ? given > 1 : given != expected_args) {
        return usage_error("numero de argumentos incorrecto para el subcomando");
    }
    if (strcmp(cmd, "write") == 0) {
        if ((content == NULL) == (local_file == NULL)) return usage_error("write requiere exactamente una de --content o --file");
    } else if (content || local_file) {
        return usage_error("--content y --file solo aplican a write");
    }

    const char *arg = given > 0 ? positional[1] : "/";
    return run(image, cmd, arg, content, local_file);
}
