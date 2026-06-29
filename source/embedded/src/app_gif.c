/**
 * @file app_gif.c
 * @brief Minimal in-memory GIF decoder (RGB565 output) for the photo viewer.
 *
 * Ported from the LVGL gifdec (Marcel Rodrigues' gifdec). Differences:
 *   - memory-only IO (no file handle), with bounds-checked reads;
 *   - composites directly to a little-endian RGB565 canvas (no LVGL color);
 *   - fixed-size LZW table (max 4096 entries) to avoid realloc.
 *
 * @version 1.0
 * @date 2026-06-26
 * @copyright Copyright (c) Tuya Inc.
 */

/* ---------------------------------------------------------------------------
 * Includes
 * --------------------------------------------------------------------------- */
#include "app_gif.h"
#include "tal_api.h"
#include "tal_memory.h"
#include <string.h>

/* ---------------------------------------------------------------------------
 * Macros
 * --------------------------------------------------------------------------- */
#if defined(ENABLE_EXT_RAM) && (ENABLE_EXT_RAM == 1)
#define GIF_MALLOC(s)   tal_psram_malloc(s)
#define GIF_FREE(p)     tal_psram_free(p)
#else
#define GIF_MALLOC(s)   tal_malloc(s)
#define GIF_FREE(p)     tal_free(p)
#endif

#define GIF_MIN(a, b)   ((a) < (b) ? (a) : (b))
#define GIF_MAX(a, b)   ((a) > (b) ? (a) : (b))

#define GD_SEEK_SET     0
#define GD_SEEK_CUR     1

/* Pack 8-bit R/G/B into little-endian RGB565 (low byte first). */
#define GIF_RGB565_LO(r, g, b)  (uint8_t)((((g) & 0x1c) << 3) | ((b) >> 3))
#define GIF_RGB565_HI(r, g, b)  (uint8_t)(((r) & 0xf8) | ((g) >> 5))

#define LZW_MAX_ENTRIES 4096

/* ---------------------------------------------------------------------------
 * Type definitions
 * --------------------------------------------------------------------------- */
typedef struct {
    uint16_t length;
    uint16_t prefix;
    uint8_t suffix;
} LZW_ENTRY_T;

typedef struct {
    int bulk;
    int nentries;
    LZW_ENTRY_T *entries;
} LZW_TABLE_T;

/* ---------------------------------------------------------------------------
 * IO helpers (bounds-checked memory reader)
 * --------------------------------------------------------------------------- */
/**
 * @brief Read len bytes from the in-memory stream into buf (zero-filled on EOF).
 * @param[in]  gif decoder handle
 * @param[out] buf destination buffer
 * @param[in]  len byte count
 * @return none
 */
static void f_gif_read(GD_GIF_T *gif, void *buf, size_t len)
{
    if (gif->rw_p + len > gif->size) {
        size_t avail = (gif->rw_p < gif->size) ? (gif->size - gif->rw_p) : 0;
        memset(buf, 0, len);
        if (avail > 0) {
            memcpy(buf, &gif->data[gif->rw_p], avail);
        }
        gif->rw_p = gif->size;
        return;
    }
    memcpy(buf, &gif->data[gif->rw_p], len);
    gif->rw_p += (uint32_t)len;
}

/**
 * @brief Seek the in-memory read cursor.
 * @param[in] gif decoder handle
 * @param[in] pos position / relative offset
 * @param[in] k   GD_SEEK_SET or GD_SEEK_CUR
 * @return new absolute cursor position
 */
static uint32_t f_gif_seek(GD_GIF_T *gif, uint32_t pos, int k)
{
    if (k == GD_SEEK_CUR) {
        gif->rw_p += pos;
    } else {
        gif->rw_p = pos;
    }
    if (gif->rw_p > gif->size) {
        gif->rw_p = gif->size;
    }
    return gif->rw_p;
}

/**
 * @brief Read a little-endian 16-bit number from the stream.
 * @param[in] gif decoder handle
 * @return the value read
 */
static uint16_t read_num(GD_GIF_T *gif)
{
    uint8_t bytes[2];
    f_gif_read(gif, bytes, 2);
    return (uint16_t)(bytes[0] + (((uint16_t)bytes[1]) << 8));
}

/* ---------------------------------------------------------------------------
 * Header / extension parsing
 * --------------------------------------------------------------------------- */
/**
 * @brief Parse the GIF header and allocate the decoder + canvas/frame buffers.
 * @param[in] base seed handle holding the bound stream pointer/size
 * @return decoder handle, or NULL on error
 */
static GD_GIF_T *gif_open(GD_GIF_T *base)
{
    uint8_t sigver[3];
    uint16_t width, height, depth;
    uint8_t fdsz, bgidx, aspect;
    int gct_sz;
    GD_GIF_T *gif = NULL;

    f_gif_read(base, sigver, 3);
    if (memcmp(sigver, "GIF", 3) != 0) {
        PR_ERR("gif: invalid signature");
        return NULL;
    }
    f_gif_read(base, sigver, 3);
    if (memcmp(sigver, "89a", 3) != 0 && memcmp(sigver, "87a", 3) != 0) {
        PR_ERR("gif: invalid version");
        return NULL;
    }

    width = read_num(base);
    height = read_num(base);
    if (width == 0 || height == 0) {
        PR_ERR("gif: zero dimension");
        return NULL;
    }

    f_gif_read(base, &fdsz, 1);
    if (!(fdsz & 0x80)) {
        PR_ERR("gif: no global color table");
        return NULL;
    }
    depth = (uint16_t)(((fdsz >> 4) & 7) + 1);
    gct_sz = 1 << ((fdsz & 0x07) + 1);
    f_gif_read(base, &bgidx, 1);
    f_gif_read(base, &aspect, 1);
    (void)aspect;

    /* One allocation: handle + RGB565 canvas (2 bytes/px) + index frame (1 byte/px). */
    uint32_t px = (uint32_t)width * height;
    gif = (GD_GIF_T *)GIF_MALLOC(sizeof(GD_GIF_T) + 3u * px);
    if (gif == NULL) {
        PR_ERR("gif: alloc %u failed", (unsigned)(sizeof(GD_GIF_T) + 3u * px));
        return NULL;
    }
    memcpy(gif, base, sizeof(GD_GIF_T));
    gif->width = width;
    gif->height = height;
    gif->depth = depth;
    gif->gct.size = gct_sz;
    f_gif_read(gif, gif->gct.colors, (size_t)(3 * gif->gct.size));
    gif->palette = &gif->gct;
    gif->bgindex = bgidx;
    gif->canvas = (uint8_t *)&gif[1];
    gif->frame = &gif->canvas[2u * px];

    /* Paint the canvas with the background color. */
    uint8_t *bgcolor = &gif->palette->colors[gif->bgindex * 3];
    uint8_t lo = GIF_RGB565_LO(bgcolor[0], bgcolor[1], bgcolor[2]);
    uint8_t hi = GIF_RGB565_HI(bgcolor[0], bgcolor[1], bgcolor[2]);
    for (uint32_t i = 0; i < px; i++) {
        gif->canvas[i * 2 + 0] = lo;
        gif->canvas[i * 2 + 1] = hi;
    }
    if (gif->bgindex) {
        memset(gif->frame, gif->bgindex, px);
    } else {
        memset(gif->frame, 0, px);
    }

    gif->anim_start = f_gif_seek(gif, 0, GD_SEEK_CUR);
    gif->loop_count = -1;
    return gif;
}

/**
 * @brief Skip a chain of GIF sub-blocks.
 * @param[in] gif decoder handle
 * @return none
 */
static void discard_sub_blocks(GD_GIF_T *gif)
{
    uint8_t size;
    do {
        f_gif_read(gif, &size, 1);
        f_gif_seek(gif, size, GD_SEEK_CUR);
    } while (size && gif->rw_p < gif->size);
}

/**
 * @brief Parse the graphic control extension (delay / transparency / disposal).
 * @param[in] gif decoder handle
 * @return none
 */
static void read_graphic_control_ext(GD_GIF_T *gif)
{
    uint8_t rdit;
    f_gif_seek(gif, 1, GD_SEEK_CUR);
    f_gif_read(gif, &rdit, 1);
    gif->gce.disposal = (rdit >> 2) & 3;
    gif->gce.input = rdit & 2;
    gif->gce.transparency = rdit & 1;
    gif->gce.delay = read_num(gif);
    f_gif_read(gif, &gif->gce.tindex, 1);
    f_gif_seek(gif, 1, GD_SEEK_CUR);
}

/**
 * @brief Parse the application extension (only NETSCAPE loop count is used).
 * @param[in] gif decoder handle
 * @return none
 */
static void read_application_ext(GD_GIF_T *gif)
{
    char app_id[8];
    char app_auth_code[3];
    uint16_t loop_count;

    f_gif_seek(gif, 1, GD_SEEK_CUR);
    f_gif_read(gif, app_id, 8);
    f_gif_read(gif, app_auth_code, 3);
    if (!strncmp(app_id, "NETSCAPE", sizeof(app_id))) {
        f_gif_seek(gif, 2, GD_SEEK_CUR);
        loop_count = read_num(gif);
        if (gif->loop_count < 0) {
            gif->loop_count = (loop_count == 0) ? 0 : (loop_count + 1);
        }
        f_gif_seek(gif, 1, GD_SEEK_CUR);
    } else {
        discard_sub_blocks(gif);
    }
}

/**
 * @brief Dispatch a GIF extension block by label.
 * @param[in] gif decoder handle
 * @return none
 */
static void read_ext(GD_GIF_T *gif)
{
    uint8_t label;
    f_gif_read(gif, &label, 1);
    switch (label) {
    case 0xF9:
        read_graphic_control_ext(gif);
        break;
    case 0xFF:
        read_application_ext(gif);
        break;
    case 0x01: /* plain text */
    case 0xFE: /* comment */
    default:
        discard_sub_blocks(gif);
        break;
    }
}

/* ---------------------------------------------------------------------------
 * LZW decode
 * --------------------------------------------------------------------------- */
/**
 * @brief Allocate a fresh LZW table sized for the maximum 4096 entries.
 * @param[in] key_size initial LZW key size in bits
 * @return table pointer, or NULL on out of memory
 */
static LZW_TABLE_T *new_table(int key_size)
{
    LZW_TABLE_T *table = (LZW_TABLE_T *)GIF_MALLOC(sizeof(LZW_TABLE_T) +
                                                   sizeof(LZW_ENTRY_T) * LZW_MAX_ENTRIES);
    if (table) {
        table->bulk = LZW_MAX_ENTRIES;
        table->nentries = (1 << key_size) + 2;
        table->entries = (LZW_ENTRY_T *)&table[1];
        for (int key = 0; key < (1 << key_size); key++) {
            table->entries[key].length = 1;
            table->entries[key].prefix = 0xFFF;
            table->entries[key].suffix = (uint8_t)key;
        }
    }
    return table;
}

/**
 * @brief Append an entry to the LZW table.
 * @param[in,out] tablep table handle
 * @param[in] length entry length
 * @param[in] prefix prefix code
 * @param[in] suffix suffix byte
 * @return 1 if the key size must grow after this add, 0 otherwise
 */
static int add_entry(LZW_TABLE_T **tablep, uint16_t length, uint16_t prefix, uint8_t suffix)
{
    LZW_TABLE_T *table = *tablep;
    if (table->nentries >= table->bulk) {
        return 0;
    }
    table->entries[table->nentries].length = length;
    table->entries[table->nentries].prefix = prefix;
    table->entries[table->nentries].suffix = suffix;
    table->nentries++;
    if ((table->nentries & (table->nentries - 1)) == 0) {
        return 1;
    }
    return 0;
}

/**
 * @brief Read one LZW key from the packed sub-block bit stream.
 * @param[in]  gif      decoder handle
 * @param[in]  key_size current key size in bits
 * @param[in,out] sub_len remaining bytes in the current sub-block
 * @param[in,out] shift   current bit shift
 * @param[in,out] byte    current byte being consumed
 * @return the LZW key, or 0x1000 on a truncated stream
 */
static uint16_t get_key(GD_GIF_T *gif, int key_size, uint8_t *sub_len, uint8_t *shift, uint8_t *byte)
{
    int bits_read;
    int rpad;
    int frag_size;
    uint16_t key = 0;

    for (bits_read = 0; bits_read < key_size; bits_read += frag_size) {
        rpad = (*shift + bits_read) % 8;
        if (rpad == 0) {
            if (*sub_len == 0) {
                f_gif_read(gif, sub_len, 1);
                if (*sub_len == 0) {
                    return 0x1000;
                }
            }
            f_gif_read(gif, byte, 1);
            (*sub_len)--;
        }
        frag_size = GIF_MIN(key_size - bits_read, 8 - rpad);
        key |= ((uint16_t)((*byte) >> rpad)) << bits_read;
    }
    key &= (uint16_t)((1 << key_size) - 1);
    *shift = (uint8_t)((*shift + key_size) % 8);
    return key;
}

/**
 * @brief Map the y-th input line to an output line for interlaced frames.
 * @param[in] h frame height
 * @param[in] y input line index
 * @return output line index
 */
static int interlaced_line_index(int h, int y)
{
    int p = (h - 1) / 8 + 1;
    if (y < p) {
        return y * 8;
    }
    y -= p;
    p = (h - 5) / 8 + 1;
    if (y < p) {
        return y * 8 + 4;
    }
    y -= p;
    p = (h - 3) / 4 + 1;
    if (y < p) {
        return y * 4 + 2;
    }
    y -= p;
    return y * 2 + 1;
}

/**
 * @brief Decompress the current sub-image's LZW data into the index frame.
 * @param[in] gif       decoder handle
 * @param[in] interlace non-zero if the frame is interlaced
 * @return 0 on success, -1 on out of memory
 */
static int read_image_data(GD_GIF_T *gif, int interlace)
{
    uint8_t sub_len, shift, byte;
    int init_key_size, key_size, table_is_full = 0;
    int frm_off, frm_size, str_len = 0, i, p, x, y;
    uint16_t key, clear, stop;
    int ret;
    LZW_TABLE_T *table;
    LZW_ENTRY_T entry = {0};
    uint32_t start, end;

    f_gif_read(gif, &byte, 1);
    key_size = (int)byte;
    if (key_size < 1 || key_size > 11) {
        return -1;
    }
    start = f_gif_seek(gif, 0, GD_SEEK_CUR);
    discard_sub_blocks(gif);
    end = f_gif_seek(gif, 0, GD_SEEK_CUR);
    f_gif_seek(gif, start, GD_SEEK_SET);
    clear = (uint16_t)(1 << key_size);
    stop = (uint16_t)(clear + 1);
    table = new_table(key_size);
    if (table == NULL) {
        return -1;
    }
    key_size++;
    init_key_size = key_size;
    sub_len = shift = 0;
    key = get_key(gif, key_size, &sub_len, &shift, &byte); /* clear code */
    frm_off = 0;
    ret = 0;
    frm_size = gif->fw * gif->fh;
    while (frm_off < frm_size) {
        if (key == clear) {
            key_size = init_key_size;
            table->nentries = (1 << (key_size - 1)) + 2;
            table_is_full = 0;
        } else if (!table_is_full) {
            ret = add_entry(&table, (uint16_t)(str_len + 1), key, entry.suffix);
            if (table->nentries == 0x1000) {
                ret = 0;
                table_is_full = 1;
            }
        }
        key = get_key(gif, key_size, &sub_len, &shift, &byte);
        if (key == clear) {
            continue;
        }
        if (key == stop || key == 0x1000) {
            break;
        }
        if (ret == 1) {
            key_size++;
        }
        if (key >= table->nentries) {
            break; /* corrupt stream guard */
        }
        entry = table->entries[key];
        str_len = entry.length;
        for (i = 0; i < str_len; i++) {
            p = frm_off + entry.length - 1;
            x = p % gif->fw;
            y = p / gif->fw;
            if (interlace) {
                y = interlaced_line_index((int)gif->fh, y);
            }
            gif->frame[(gif->fy + y) * gif->width + gif->fx + x] = entry.suffix;
            if (entry.prefix == 0xFFF) {
                break;
            } else {
                entry = table->entries[entry.prefix];
            }
        }
        frm_off += str_len;
        if (key < table->nentries - 1 && !table_is_full) {
            table->entries[table->nentries - 1].suffix = entry.suffix;
        }
    }
    GIF_FREE(table);
    if (key == stop) {
        f_gif_read(gif, &sub_len, 1);
    }
    f_gif_seek(gif, end, GD_SEEK_SET);
    return 0;
}

/**
 * @brief Read the image descriptor (+ optional LCT) then decode the sub-image.
 * @param[in] gif decoder handle
 * @return 0 on success, -1 on error
 */
static int read_image(GD_GIF_T *gif)
{
    uint8_t fisrz;
    int interlace;

    gif->fx = read_num(gif);
    gif->fy = read_num(gif);
    gif->fw = read_num(gif);
    gif->fh = read_num(gif);
    /* Clamp the sub-image rect to the canvas. */
    if (gif->fx + gif->fw > gif->width || gif->fy + gif->fh > gif->height) {
        return -1;
    }
    f_gif_read(gif, &fisrz, 1);
    interlace = fisrz & 0x40;
    if (fisrz & 0x80) {
        gif->lct.size = 1 << ((fisrz & 0x07) + 1);
        f_gif_read(gif, gif->lct.colors, (size_t)(3 * gif->lct.size));
        gif->palette = &gif->lct;
    } else {
        gif->palette = &gif->gct;
    }
    return read_image_data(gif, interlace);
}

/* ---------------------------------------------------------------------------
 * Compositing
 * --------------------------------------------------------------------------- */
/**
 * @brief Paint the current sub-image rect onto an RGB565 buffer.
 * @param[in]  gif    decoder handle
 * @param[out] buffer RGB565 destination (w*h*2 bytes)
 * @return none
 */
static void render_frame_rect(GD_GIF_T *gif, uint8_t *buffer)
{
    int i, j, k;
    uint8_t index, *color;
    i = gif->fy * gif->width + gif->fx;
    for (j = 0; j < gif->fh; j++) {
        for (k = 0; k < gif->fw; k++) {
            index = gif->frame[(gif->fy + j) * gif->width + gif->fx + k];
            if (!gif->gce.transparency || index != gif->gce.tindex) {
                color = &gif->palette->colors[index * 3];
                buffer[(i + k) * 2 + 0] = GIF_RGB565_LO(color[0], color[1], color[2]);
                buffer[(i + k) * 2 + 1] = GIF_RGB565_HI(color[0], color[1], color[2]);
            }
        }
        i += gif->width;
    }
}

/**
 * @brief Apply the previous frame's disposal method to the canvas.
 * @param[in] gif decoder handle
 * @return none
 */
static void dispose(GD_GIF_T *gif)
{
    int i, j, k;
    uint8_t *bgcolor;
    switch (gif->gce.disposal) {
    case 2: /* restore to background color */
        bgcolor = &gif->palette->colors[gif->bgindex * 3];
        uint8_t lo = GIF_RGB565_LO(bgcolor[0], bgcolor[1], bgcolor[2]);
        uint8_t hi = GIF_RGB565_HI(bgcolor[0], bgcolor[1], bgcolor[2]);
        i = gif->fy * gif->width + gif->fx;
        for (j = 0; j < gif->fh; j++) {
            for (k = 0; k < gif->fw; k++) {
                gif->canvas[(i + k) * 2 + 0] = lo;
                gif->canvas[(i + k) * 2 + 1] = hi;
            }
            i += gif->width;
        }
        break;
    case 3: /* restore to previous: leave canvas untouched */
        break;
    default:
        render_frame_rect(gif, gif->canvas);
        break;
    }
}

/* ---------------------------------------------------------------------------
 * Public API
 * --------------------------------------------------------------------------- */
/**
 * @brief Open a GIF held entirely in memory.
 * @param[in] data pointer to the GIF byte stream (must stay valid until close)
 * @param[in] size length of the byte stream in bytes
 * @return decoder handle, or NULL on error
 */
GD_GIF_T *gd_open_gif_data(const void *data, uint32_t size)
{
    if (data == NULL || size < 13) {
        return NULL;
    }
    GD_GIF_T base;
    memset(&base, 0, sizeof(base));
    base.data = (const uint8_t *)data;
    base.size = size;
    base.rw_p = 0;
    return gif_open(&base);
}

/**
 * @brief Advance to and decode the next frame.
 * @param[in] gif decoder handle
 * @return 1 if a frame was decoded, 0 on GIF trailer (end), -1 on error
 */
int gd_get_frame(GD_GIF_T *gif)
{
    char sep;

    dispose(gif);
    f_gif_read(gif, (uint8_t *)&sep, 1);
    while (sep != ',') {
        if (sep == ';') {
            f_gif_seek(gif, gif->anim_start, GD_SEEK_SET);
            if (gif->loop_count == 1 || gif->loop_count < 0) {
                return 0;
            } else if (gif->loop_count > 1) {
                gif->loop_count--;
            }
        } else if (sep == '!') {
            read_ext(gif);
        } else {
            return -1;
        }
        if (gif->rw_p >= gif->size) {
            return 0;
        }
        f_gif_read(gif, (uint8_t *)&sep, 1);
    }
    if (read_image(gif) == -1) {
        return -1;
    }
    return 1;
}

/**
 * @brief Composite the current frame onto the canvas (RGB565).
 * @param[in]  gif    decoder handle
 * @param[out] canvas destination RGB565 buffer (w*h*2 bytes); pass gif->canvas
 * @return none
 */
void gd_render_frame(GD_GIF_T *gif, uint8_t *canvas)
{
    render_frame_rect(gif, canvas);
}

/**
 * @brief Rewind playback to the first frame.
 * @param[in] gif decoder handle
 * @return none
 */
void gd_rewind(GD_GIF_T *gif)
{
    gif->loop_count = -1;
    f_gif_seek(gif, gif->anim_start, GD_SEEK_SET);
}

/**
 * @brief Release the decoder handle.
 * @param[in] gif decoder handle (may be NULL)
 * @return none
 */
void gd_close_gif(GD_GIF_T *gif)
{
    if (gif != NULL) {
        GIF_FREE(gif);
    }
}
