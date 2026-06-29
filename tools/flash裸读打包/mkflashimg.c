/**
 * @file mkflashimg.c
 * @brief Host-side packer for the internal-flash JPEG photo region (0x6cb000).
 *
 * Packs every *.jpg / *.jpeg file in a source directory into a single binary
 * with a small index header, ready to flash to 0x6cb000 with tyutool. The
 * firmware (app_photo_flash.c) reads this layout back with tkl_flash_read().
 *
 * On-flash layout (little-endian), offsets relative to the flash base:
 *   header : magic(u32)=0x4F544850 version(u32)=1 count(u32) reserved(u32)
 *   table  : count * { offset(u32), size(u32) }
 *   data   : count JPEG blobs back to back
 *
 * Build:
 *   cc -O2 mkflashimg.c -o mkflashimg
 *
 * Usage:
 *   ./mkflashimg <src_dir> <out.bin> [region_size]
 *   region_size default = 1048576 (1 MB)
 *
 * @version 1.0
 * @date 2026-06-25
 * @copyright Copyright (c) Tuya Inc.
 */

#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define PHOTO_FLASH_MAGIC    0x4F544850u   /* "PHTO" */
#define PHOTO_FLASH_VERSION  1u
#define PHOTO_FLASH_MAX      64

typedef struct {
    char    *path;   /* full source path */
    char    *name;   /* base name        */
    uint32_t size;   /* file size        */
} src_file_t;

static int is_jpeg(const char *name)
{
    size_t n = strlen(name);
    if (n >= 4 && strcasecmp(name + n - 4, ".jpg") == 0) {
        return 1;
    }
    if (n >= 5 && strcasecmp(name + n - 5, ".jpeg") == 0) {
        return 1;
    }
    return 0;
}

static int cmp_name(const void *a, const void *b)
{
    const src_file_t *fa = (const src_file_t *)a;
    const src_file_t *fb = (const src_file_t *)b;
    return strcmp(fa->name, fb->name);
}

static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)((v >> 8) & 0xff);
    p[2] = (uint8_t)((v >> 16) & 0xff);
    p[3] = (uint8_t)((v >> 24) & 0xff);
}

int main(int argc, char *argv[])
{
    if (argc < 3) {
        fprintf(stderr,
                "usage: %s <src_dir> <out.bin> [region_size]\n"
                "       region_size default = 1048576 (1 MB)\n",
                argv[0]);
        return 2;
    }

    const char *src_dir = argv[1];
    const char *out_path = argv[2];
    uint32_t region_size = (argc > 3) ? (uint32_t)strtoul(argv[3], NULL, 0) : (1024u * 1024u);

    DIR *d = opendir(src_dir);
    if (d == NULL) {
        fprintf(stderr, "error: opendir %s failed\n", src_dir);
        return 1;
    }

    src_file_t files[PHOTO_FLASH_MAX];
    int count = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.' || !is_jpeg(ent->d_name)) {
            continue;
        }
        if (count >= PHOTO_FLASH_MAX) {
            fprintf(stderr, "error: too many images (max %d)\n", PHOTO_FLASH_MAX);
            closedir(d);
            return 1;
        }
        char full[1024];
        snprintf(full, sizeof(full), "%s/%s", src_dir, ent->d_name);
        struct stat st;
        if (stat(full, &st) != 0 || !S_ISREG(st.st_mode)) {
            continue;
        }
        files[count].path = strdup(full);
        files[count].name = strdup(ent->d_name);
        files[count].size = (uint32_t)st.st_size;
        count++;
    }
    closedir(d);

    if (count == 0) {
        fprintf(stderr, "error: no *.jpg / *.jpeg found in %s\n", src_dir);
        return 1;
    }

    qsort(files, count, sizeof(src_file_t), cmp_name);

    uint32_t header_bytes = 16u;
    uint32_t table_bytes = (uint32_t)count * 8u;
    uint32_t data_off = header_bytes + table_bytes;

    /* Build header + table. */
    uint32_t cursor = data_off;
    uint8_t head[16 + PHOTO_FLASH_MAX * 8];
    put_u32(head + 0, PHOTO_FLASH_MAGIC);
    put_u32(head + 4, PHOTO_FLASH_VERSION);
    put_u32(head + 8, (uint32_t)count);
    put_u32(head + 12, 0u);
    for (int i = 0; i < count; i++) {
        put_u32(head + 16 + i * 8 + 0, cursor);          /* offset */
        put_u32(head + 16 + i * 8 + 4, files[i].size);   /* size   */
        cursor += files[i].size;
    }

    uint32_t total = cursor;
    if (total > region_size) {
        fprintf(stderr, "error: packed size %u > region %u (reduce/shrink images)\n",
                total, region_size);
        return 1;
    }

    FILE *out = fopen(out_path, "wb");
    if (out == NULL) {
        fprintf(stderr, "error: open output %s failed\n", out_path);
        return 1;
    }
    fwrite(head, 1, data_off, out);

    printf("region: %u bytes, header+table: %u bytes\n", region_size, data_off);
    for (int i = 0; i < count; i++) {
        FILE *in = fopen(files[i].path, "rb");
        if (in == NULL) {
            fprintf(stderr, "error: open %s failed\n", files[i].path);
            fclose(out);
            return 1;
        }
        uint8_t buf[8192];
        size_t rd;
        uint32_t wrote = 0;
        while ((rd = fread(buf, 1, sizeof(buf), in)) > 0) {
            fwrite(buf, 1, rd, out);
            wrote += (uint32_t)rd;
        }
        fclose(in);
        printf("  [%d] %-32s %u bytes\n", i, files[i].name, wrote);
    }
    fclose(out);

    printf("packed %d image(s) -> %s (%u bytes used / %u region)\n",
           count, out_path, total, region_size);
    return 0;
}
