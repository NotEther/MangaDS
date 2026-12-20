#include "image.h"
#include "limits.h"
#include <algorithm>
#include <cmath>
#include <csetjmp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <jpeglib.h>
#include <png.h>
#include <webp/decode.h>

static const int kMaxSide = 16383;
static const size_t kMaxBitmapBytes = 24u << 20;
static const size_t kMaxInterlacedBytes = 32u << 20;

static bool fits(const std::vector<uint8_t>& d, const Bitmap& out, uint64_t work, std::string& err) {
    const uint64_t need = d.size() + (uint64_t)out.w * out.h * 3 + work;
    if (need <= memoryLimits.decode && roomFor(need)) return true;
    err = need <= memoryLimits.decode ? "Not enough free memory for this page" : "Page is too big for this console";
    return false;
}

void targetSize(const Target& t, int srcW, int srcH, int& outW, int& outH) {
    int64_t w = srcW, h = srcH;
    if (t.kind == Target::Width || t.kind == Target::Fit) {
        bool byWidth = t.kind == Target::Width || (int64_t)t.a * srcH <= (int64_t)t.b * srcW;
        w = byWidth ? t.a : ((int64_t)srcW * t.b + srcH / 2) / srcH;
        h = byWidth ? ((int64_t)srcH * t.a + srcW / 2) / srcW : t.b;
    } else if (t.kind == Target::Fill) {
        bool byWidth = (int64_t)t.a * srcH >= (int64_t)t.b * srcW;
        w = byWidth ? t.a : ((int64_t)srcW * t.b + srcH - 1) / srcH;
        h = byWidth ? ((int64_t)srcH * t.a + srcW - 1) / srcW : t.b;
    } else {
        int limit = srcW > srcH ? t.a * 2 : t.a;
        if (srcW > limit) {
            w = limit;
            h = ((int64_t)srcH * limit + srcW / 2) / srcW;
        }
    }
    outW = (int)std::max<int64_t>(1, w);
    outH = (int)std::max<int64_t>(1, h);
}

static bool setSize(int srcW, int srcH, Target t, Bitmap& out, ImageInfo& info,
                    std::string& err) {
    info.srcW = srcW;
    info.srcH = srcH;
    if (srcW <= 0 || srcH <= 0 || srcW > kMaxSide || srcH > kMaxSide) {
        err = "Page dimensions are not supported";
        return false;
    }
    targetSize(t, srcW, srcH, out.w, out.h);
    out.order = t.order;
    if (t.order == Order::Upright) out.w *= t.dense;
    if (t.order == Order::Sideways) out.h *= t.dense;
    uint64_t bytes = (uint64_t)out.w * out.h * 3;
    if (t.order != Order::Rgb && bytes > memoryLimits.screen) {  // very long strips: less detail
        double k = sqrt((double)memoryLimits.screen / bytes);
        out.w = std::max(1, (int)(out.w * k));
        out.h = std::max(1, (int)(out.h * k));
    } else if (bytes > kMaxBitmapBytes) {
        err = "Page is too large";
        return false;
    }
    return true;
}

static int be16(const uint8_t* p) { return p[0] << 8 | p[1]; }

bool imageSize(const std::vector<uint8_t>& d, int& w, int& h) {
    if (d.size() > 24 && png_sig_cmp(d.data(), 0, 8) == 0) {
        w = be16(&d[18]);
        h = be16(&d[22]);
        return true;
    }
    if (d.size() > 4 && d[0] == 0xff && d[1] == 0xd8) {
        for (size_t p = 2; p + 9 < d.size();) {
            if (d[p] != 0xff) return false;
            int m = d[p + 1];
            if (m == 0xff) { p++; continue; }
            if (m >= 0xc0 && m <= 0xcf && m != 0xc4 && m != 0xc8 && m != 0xcc) {
                h = be16(&d[p + 5]);
                w = be16(&d[p + 7]);
                return true;
            }
            p += 2 + be16(&d[p + 2]);
        }
        return false;
    }
    return WebPGetInfo(d.data(), d.size(), &w, &h) != 0;
}

// ---- JPEG. Every object lives in the struct so an error longjmp skips no destructors.
struct JpegJob {
    jpeg_decompress_struct c;
    jpeg_error_mgr e;
    jmp_buf jump;
    char msg[JMSG_LENGTH_MAX];
    std::unique_ptr<RowScaler> scaler;
    std::vector<uint8_t> row;
};

static void jpegFail(j_common_ptr c) {
    JpegJob* j = (JpegJob*)c->client_data;
    (*c->err->format_message)(c, j->msg);
    longjmp(j->jump, 1);
}
static void jpegQuiet(j_common_ptr) {}

// Progressive pages have to be held in memory whole before they can be shown.
static uint64_t wholeJpeg(const jpeg_decompress_struct& c) {
    uint64_t blocks = 0;
    for (int i = 0; i < c.num_components; i++)
        blocks += (uint64_t)c.comp_info[i].width_in_blocks * c.comp_info[i].height_in_blocks;
    return blocks * DCTSIZE2 * sizeof(JCOEF);
}

static bool decodeJpeg(JpegJob& j, const std::vector<uint8_t>& d, Target target, Bitmap& out,
                       ImageInfo& info, std::string& err) {
    memset(&j.c, 0, sizeof j.c);
    j.c.err = jpeg_std_error(&j.e);
    j.e.error_exit = jpegFail;
    j.e.output_message = jpegQuiet;
    j.c.client_data = &j;
    if (setjmp(j.jump)) {
        err = j.msg;
        jpeg_destroy_decompress(&j.c);
        return false;
    }
    jpeg_create_decompress(&j.c);
    j.c.client_data = &j;
    jpeg_mem_src(&j.c, d.data(), d.size());
    jpeg_read_header(&j.c, TRUE);
    if (!setSize(j.c.image_width, j.c.image_height, target, out, info, err) ||
        !fits(d, out, jpeg_has_multiple_scans(&j.c) ? wholeJpeg(j.c) : 0, err)) {
        jpeg_destroy_decompress(&j.c);
        return false;
    }
    j.c.out_color_space = j.c.num_components == 1 ? JCS_GRAYSCALE : JCS_RGB;
    // Let the decoder itself shrink the page, as long as it stays at least as large as needed.
    j.c.scale_denom = 8;
    for (j.c.scale_num = 1; j.c.scale_num < 8; j.c.scale_num++) {
        jpeg_calc_output_dimensions(&j.c);
        if ((int)j.c.output_width >= out.w && (int)j.c.output_height >= out.h) break;
    }
    jpeg_start_decompress(&j.c);
    j.scaler.reset(new RowScaler(j.c.output_width, j.c.output_height, j.c.output_components, out));
    j.row.resize((size_t)j.c.output_width * j.c.output_components);
    while (j.c.output_scanline < j.c.output_height) {
        JSAMPROW r = j.row.data();
        if (jpeg_read_scanlines(&j.c, &r, 1) == 1) j.scaler->addRow(r);
    }
    jpeg_finish_decompress(&j.c);
    jpeg_destroy_decompress(&j.c);
    return true;
}

// ---- PNG
struct PngJob {
    png_structp png = nullptr;
    png_infop info = nullptr;
    const std::vector<uint8_t>* data;
    size_t pos = 0;
    char msg[96] = "Damaged PNG";
    std::unique_ptr<RowScaler> scaler;
    std::vector<uint8_t> pixels;
    std::vector<png_bytep> rows;
    ~PngJob() { png_destroy_read_struct(&png, &info, nullptr); }
};

static void pngFail(png_structp p, png_const_charp m) {
    PngJob* j = (PngJob*)png_get_error_ptr(p);
    snprintf(j->msg, sizeof j->msg, "PNG: %s", m);
    longjmp(png_jmpbuf(p), 1);
}
static void pngQuiet(png_structp, png_const_charp) {}
static void pngRead(png_structp p, png_bytep out, png_size_t n) {
    PngJob* j = (PngJob*)png_get_io_ptr(p);
    if (n > j->data->size() - j->pos) png_error(p, "page is cut off");
    memcpy(out, j->data->data() + j->pos, n);
    j->pos += n;
}

static bool decodePng(PngJob& j, const std::vector<uint8_t>& d, Target target, Bitmap& out,
                      ImageInfo& info, std::string& err) {
    j.data = &d;
    j.png = png_create_read_struct(PNG_LIBPNG_VER_STRING, &j, pngFail, pngQuiet);
    if (j.png) j.info = png_create_info_struct(j.png);
    if (!j.info) { err = "Out of memory"; return false; }
    if (setjmp(png_jmpbuf(j.png))) { err = j.msg; return false; }

    png_set_read_fn(j.png, &j, pngRead);
    png_read_info(j.png, j.info);
    int w = png_get_image_width(j.png, j.info), h = png_get_image_height(j.png, j.info);
    if (!setSize(w, h, target, out, info, err)) return false;
    png_set_expand(j.png);
    png_set_strip_16(j.png);
    if (png_get_color_type(j.png, j.info) & PNG_COLOR_MASK_ALPHA ||
        png_get_valid(j.png, j.info, PNG_INFO_tRNS)) {
        png_color_16 white = {};
        white.red = white.green = white.blue = white.gray = 255;
        png_set_background(j.png, &white, PNG_BACKGROUND_GAMMA_SCREEN, 0, 1.0);
    }
    int passes = png_set_interlace_handling(j.png);
    png_read_update_info(j.png, j.info);
    int ch = png_get_channels(j.png, j.info);
    size_t stride = png_get_rowbytes(j.png, j.info);
    if (ch != 1 && ch != 3) { err = "Unsupported PNG type"; return false; }
    if (!fits(d, out, passes == 1 ? 0 : (uint64_t)stride * h, err)) return false;

    j.scaler.reset(new RowScaler(w, h, ch, out));
    if (passes == 1) {
        j.pixels.resize(stride);
        for (int y = 0; y < h; y++) {
            png_read_row(j.png, j.pixels.data(), nullptr);
            j.scaler->addRow(j.pixels.data());
        }
    } else {
        if (stride * h > kMaxInterlacedBytes) { err = "Interlaced PNG is too large"; return false; }
        j.pixels.resize(stride * h);
        j.rows.resize(h);
        for (int y = 0; y < h; y++) j.rows[y] = &j.pixels[stride * y];
        png_read_image(j.png, j.rows.data());
        for (int y = 0; y < h; y++) j.scaler->addRow(j.rows[y]);
    }
    return true;
}

// ---- WebP
static bool decodeWebp(const std::vector<uint8_t>& d, Target target, Bitmap& out, ImageInfo& info,
                       std::string& err) {
    WebPDecoderConfig c;
    if (!WebPInitDecoderConfig(&c) || WebPGetFeatures(d.data(), d.size(), &c.input) != VP8_STATUS_OK) {
        err = "Damaged WebP";
        return false;
    }
    if (c.input.has_animation) { err = "Animated WebP is not supported"; return false; }
    if (!setSize(c.input.width, c.input.height, target, out, info, err)) return false;
    // Lossless WebP is unpacked whole at 4 bytes a pixel, see-through areas at one.
    const uint64_t pixels = (uint64_t)c.input.width * c.input.height;
    const uint64_t whole = c.input.format == 2 ? pixels * 4 : c.input.has_alpha ? pixels : 0;
    if (!fits(d, out, whole + (uint64_t)out.w * out.h * 3, err)) return false;
    std::vector<uint8_t> px((size_t)out.w * out.h * 3);
    c.options.use_scaling = 1;
    c.options.scaled_width = out.w;
    c.options.scaled_height = out.h;
    c.output.colorspace = MODE_RGB;
    c.output.is_external_memory = 1;
    c.output.u.RGBA.rgba = px.data();
    c.output.u.RGBA.stride = out.w * 3;
    c.output.u.RGBA.size = px.size();
    VP8StatusCode s = WebPDecode(d.data(), d.size(), &c);
    WebPFreeDecBuffer(&c.output);
    if (s != VP8_STATUS_OK) { err = "Damaged WebP"; return false; }
    if (out.order == Order::Rgb) {
        out.rgb.swap(px);
    } else {
        RowScaler copy(out.w, out.h, 3, out);  // same size: only puts pixels in screen order
        for (int y = 0; y < out.h; y++) copy.addRow(&px[(size_t)y * out.w * 3]);
    }
    return true;
}

bool decodeImage(const std::vector<uint8_t>& d, Target target, Bitmap& out, ImageInfo& info,
                std::string& err) {
    bool ok = false;
    if (d.size() > 3 && d[0] == 0xff && d[1] == 0xd8) {
        info.kind = "JPEG";
        std::unique_ptr<JpegJob> j(new JpegJob);
        ok = decodeJpeg(*j, d, target, out, info, err);
    } else if (d.size() > 8 && png_sig_cmp(d.data(), 0, 8) == 0) {
        info.kind = "PNG";
        std::unique_ptr<PngJob> j(new PngJob);
        ok = decodePng(*j, d, target, out, info, err);
    } else if (d.size() > 12 && !memcmp(d.data(), "RIFF", 4) && !memcmp(&d[8], "WEBP", 4)) {
        info.kind = "WebP";
        ok = decodeWebp(d, target, out, info, err);
    } else {
        err = "Not a JPEG, PNG or WebP image";
    }
    if (!ok) out = Bitmap();
    return ok;
}

// ---- JPEG writing
static bool isGray(const Bitmap& b) {
    size_t n = b.rgb.size() / 3, coloured = 0;
    for (size_t i = 0; i < n; i++) {
        const uint8_t* p = &b.rgb[i * 3];
        int lo = p[0] < p[1] ? p[0] : p[1], hi = p[0] > p[1] ? p[0] : p[1];
        if (p[2] < lo) lo = p[2];
        if (p[2] > hi) hi = p[2];
        coloured += hi - lo > 28;
    }
    return coloured * 500 < n;
}

struct JpegOut {
    jpeg_compress_struct c;
    jpeg_error_mgr e;
    jmp_buf jump;
    unsigned char* mem = nullptr;
    unsigned long size = 0;
    std::vector<uint8_t> row;
    ~JpegOut() { free(mem); }
};
static void jpegOutFail(j_common_ptr c) { longjmp(((JpegOut*)c->client_data)->jump, 1); }

static bool encode(JpegOut& j, const Bitmap& in, int quality, bool gray) {
    memset(&j.c, 0, sizeof j.c);
    j.c.err = jpeg_std_error(&j.e);
    j.e.error_exit = jpegOutFail;
    j.e.output_message = jpegQuiet;
    j.c.client_data = &j;
    if (setjmp(j.jump)) {
        jpeg_destroy_compress(&j.c);
        return false;
    }
    jpeg_create_compress(&j.c);
    j.c.client_data = &j;
    jpeg_mem_dest(&j.c, &j.mem, &j.size);
    j.c.image_width = in.w;
    j.c.image_height = in.h;
    j.c.input_components = gray ? 1 : 3;
    j.c.in_color_space = gray ? JCS_GRAYSCALE : JCS_RGB;
    jpeg_set_defaults(&j.c);
    jpeg_set_quality(&j.c, quality, TRUE);
    j.c.optimize_coding = TRUE;
    jpeg_start_compress(&j.c, TRUE);
    j.row.resize((size_t)in.w * j.c.input_components);
    while (j.c.next_scanline < j.c.image_height) {
        const uint8_t* s = &in.rgb[(size_t)j.c.next_scanline * in.w * 3];
        if (gray)
            for (int x = 0; x < in.w; x++, s += 3)
                j.row[x] = (uint8_t)((s[0] * 77 + s[1] * 150 + s[2] * 29) >> 8);
        else
            memcpy(j.row.data(), s, j.row.size());
        JSAMPROW r = j.row.data();
        jpeg_write_scanlines(&j.c, &r, 1);
    }
    jpeg_finish_compress(&j.c);
    jpeg_destroy_compress(&j.c);
    return true;
}

bool encodeJpeg(const Bitmap& in, int quality, bool forceGray, std::vector<uint8_t>& out) {
    std::unique_ptr<JpegOut> j(new JpegOut);
    if (in.rgb.empty() || !encode(*j, in, quality, forceGray || isGray(in))) return false;
    out.assign(j->mem, j->mem + j->size);
    return true;
}

// ---- Lossless JPEG repacking
static bool planeEmpty(JpegJob& in, jvirt_barray_ptr plane, int comp) {
    const jpeg_component_info& c = in.c.comp_info[comp];
    for (JDIMENSION row = 0; row < c.height_in_blocks; row++) {
        JBLOCKARRAY b = (*in.c.mem->access_virt_barray)((j_common_ptr)&in.c, plane, row, 1, FALSE);
        const JCOEF* p = b[0][0];
        for (size_t i = 0; i < (size_t)c.width_in_blocks * DCTSIZE2; i++)
            if (p[i]) return false;
    }
    return true;
}

static bool repack(JpegJob& in, JpegOut& out, const std::vector<uint8_t>& d) {
    memset(&in.c, 0, sizeof in.c);
    memset(&out.c, 0, sizeof out.c);
    in.c.err = jpeg_std_error(&in.e);
    in.e.error_exit = jpegFail;
    in.e.output_message = jpegQuiet;
    in.c.client_data = &in;
    out.c.err = jpeg_std_error(&out.e);
    out.e.error_exit = jpegOutFail;
    out.e.output_message = jpegQuiet;
    out.c.client_data = &out;
    // Either side may fail, so both jumps clean up both.
    if (setjmp(in.jump) || setjmp(out.jump)) {
        jpeg_destroy_compress(&out.c);
        jpeg_destroy_decompress(&in.c);
        return false;
    }
    jpeg_create_decompress(&in.c);
    in.c.client_data = &in;
    jpeg_create_compress(&out.c);
    out.c.client_data = &out;
    jpeg_mem_src(&in.c, d.data(), d.size());
    jpeg_read_header(&in.c, TRUE);
    if (d.size() * 2 + wholeJpeg(in.c) > memoryLimits.decode || !roomFor(d.size() * 2 + wholeJpeg(in.c))) {
        jpeg_destroy_compress(&out.c);
        jpeg_destroy_decompress(&in.c);
        return false;
    }
    jvirt_barray_ptr* planes = jpeg_read_coefficients(&in.c);
    jpeg_copy_critical_parameters(&in.c, &out.c);
    if (in.c.jpeg_color_space == JCS_YCbCr && in.c.num_components == 3 &&
        planeEmpty(in, planes[1], 1) && planeEmpty(in, planes[2], 2)) {
        const int table = out.c.comp_info[0].quant_tbl_no;
        jpeg_set_colorspace(&out.c, JCS_GRAYSCALE);
        out.c.comp_info[0].quant_tbl_no = table;
    }
    out.c.optimize_coding = TRUE;
    jpeg_mem_dest(&out.c, &out.mem, &out.size);
    jpeg_write_coefficients(&out.c, planes);
    jpeg_finish_compress(&out.c);
    jpeg_destroy_compress(&out.c);
    const bool clean = in.e.num_warnings == 0;  // a damaged page is better left as it is
    jpeg_finish_decompress(&in.c);
    jpeg_destroy_decompress(&in.c);
    return clean;
}

bool repackJpeg(const std::vector<uint8_t>& in, std::vector<uint8_t>& out) {
    if (in.size() < 4 || in[0] != 0xff || in[1] != 0xd8) return false;
    std::unique_ptr<JpegJob> a(new JpegJob);
    std::unique_ptr<JpegOut> b(new JpegOut);
    if (!repack(*a, *b, in)) return false;
    out.assign(b->mem, b->mem + b->size);
    return true;
}
