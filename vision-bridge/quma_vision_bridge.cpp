// -*- coding: utf-8 -*-
// Quma 视觉桥 DLL：图片字节 -> Qwen4 视觉向量（供 quma-server 调用）
// 依赖：llama-b13526 的 mtmd.dll / llama.dll / ggml.dll + mmproj-BF16.gguf + Qwen4 vocab-only GGUF
#include <cstdio>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include <mutex>
#include <windows.h>
#include <wincodec.h>

#define QV_API __declspec(dllexport)

struct mtmd_context_params {
    bool use_gpu; void * device; bool print_timings; int n_threads;
    const char * image_marker; const char * media_marker; int flash_attn_type;
    bool warmup; int image_min_tokens; int image_max_tokens;
    void * cb_eval; void * cb_eval_user_data; int32_t batch_max_tokens;
    void * progress_callback; void * progress_callback_user_data;
};
struct mtmd_input_text { const char * text; size_t text_len; bool add_special; bool parse_special; };
struct mtmd_bitmap; struct mtmd_input_chunk; struct mtmd_input_chunks; struct mtmd_context;
enum mtmd_input_chunk_type { MTMD_INPUT_CHUNK_TYPE_TEXT, MTMD_INPUT_CHUNK_TYPE_IMAGE, MTMD_INPUT_CHUNK_TYPE_AUDIO };

struct llama_model_params_stub {
    void * devices; void * tensor_buft_overrides; int32_t n_gpu_layers;
    int32_t split_mode; int32_t load_mode; int32_t lazy_mode; int32_t main_gpu;
    const float * tensor_split; void * progress_callback; void * progress_callback_user_data;
    void * kv_overrides; bool vocab_only; bool check_tensors; bool use_extra_bufts;
    bool no_host; bool no_alloc; bool load_mtp;
};

template <typename T> static T sym(HMODULE h, const char * name) {
    return reinterpret_cast<T>(GetProcAddress(h, name));
}

struct QumaVisionCtx {
    HMODULE hmtmd = nullptr, hllama = nullptr, hggml = nullptr;
    void * vmodel = nullptr;
    mtmd_context * mctx = nullptr;
    std::string marker;
    std::mutex mtx;

    void * (*mtmd_init_from_file)(const char *, const void *, mtmd_context_params) = nullptr;
    void (*mtmd_free)(mtmd_context *) = nullptr;
    mtmd_context_params (*mtmd_context_params_default)(void) = nullptr;
    mtmd_bitmap * (*mtmd_bitmap_init)(uint32_t, uint32_t, const unsigned char *) = nullptr;
    void (*mtmd_bitmap_free)(mtmd_bitmap *) = nullptr;
    mtmd_input_chunks * (*mtmd_input_chunks_init)(void) = nullptr;
    void (*mtmd_input_chunks_free)(mtmd_input_chunks *) = nullptr;
    size_t (*mtmd_input_chunks_size)(const mtmd_input_chunks *) = nullptr;
    const mtmd_input_chunk * (*mtmd_input_chunks_get)(const mtmd_input_chunks *, size_t) = nullptr;
    int (*mtmd_input_chunk_get_type)(const mtmd_input_chunk *) = nullptr;
    size_t (*mtmd_input_chunk_get_n_tokens)(const mtmd_input_chunk *) = nullptr;
    const void * (*mtmd_input_chunk_get_tokens_image)(const mtmd_input_chunk *) = nullptr;
    int32_t (*mtmd_image_tokens_get_nx)(const void *) = nullptr;
    int32_t (*mtmd_image_tokens_get_ny)(const void *) = nullptr;
    size_t (*mtmd_image_tokens_get_n_pos)(const void *) = nullptr;
    struct mtmd_decoder_pos { uint32_t t, x, y, z; };
    mtmd_decoder_pos (*mtmd_image_tokens_get_decoder_pos)(const void *, int32_t, size_t) = nullptr;
    void (*mtmd_bitmap_set_mergeable)(mtmd_bitmap *, bool) = nullptr;
    void (*mtmd_bitmap_set_is_video)(mtmd_bitmap *, bool) = nullptr;
    int32_t (*mtmd_tokenize_from_parts)(const mtmd_context *, mtmd_input_chunks *, const void * const *, size_t, bool) = nullptr;
    int32_t (*mtmd_tokenize)(const mtmd_context *, mtmd_input_chunks *, const mtmd_input_text *, const mtmd_bitmap * const *, size_t) = nullptr;
    int32_t (*mtmd_encode_chunk)(mtmd_context *, const mtmd_input_chunk *) = nullptr;
    float * (*mtmd_get_output_embd)(mtmd_context *) = nullptr;
    const char * (*mtmd_default_marker)(void) = nullptr;
    void (*ggml_backend_load_all_from_path)(const char *) = nullptr;
    void * (*ggml_backend_dev_by_name)(const char *) = nullptr;
    size_t (*ggml_backend_dev_count)(void) = nullptr;
    void * (*ggml_backend_dev_get)(size_t) = nullptr;
    void * (*llama_model_load_from_file)(const char *, llama_model_params_stub) = nullptr;
    void (*llama_model_free)(const void *) = nullptr;
    llama_model_params_stub (*llama_model_default_params)(void) = nullptr;
};

// 用 WIC 从内存字节解码图片为 RGB24（支持 PNG/JPEG/BMP/GIF/TIFF）
static bool decode_image_wic_mem(const unsigned char * data, size_t len,
                                 std::vector<unsigned char> & rgb, unsigned & w, unsigned & h) {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool need_uninit = (hr == S_OK || hr == S_FALSE);
    bool ok = false;
    IWICImagingFactory * fac = nullptr;
    IStream * stream = nullptr;
    IWICBitmapDecoder * dec = nullptr;
    IWICBitmapFrameDecode * frame = nullptr;
    IWICFormatConverter * conv = nullptr;

    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_IWICImagingFactory, (void **) &fac))) goto done;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream))) goto done;
    {
        ULONG written = 0;
        if (FAILED(stream->Write(data, (ULONG) len, &written))) goto done;
        LARGE_INTEGER zero = {};
        stream->Seek(zero, STREAM_SEEK_SET, nullptr);
    }
    if (FAILED(fac->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnLoad, &dec))) goto done;
    if (FAILED(dec->GetFrame(0, &frame))) goto done;
    if (FAILED(fac->CreateFormatConverter(&conv))) goto done;
    if (FAILED(conv->Initialize(frame, GUID_WICPixelFormat24bppRGB, WICBitmapDitherTypeNone,
                                nullptr, 0.0, WICBitmapPaletteTypeCustom))) goto done;
    if (FAILED(conv->GetSize(&w, &h))) goto done;
    rgb.resize((size_t) w * h * 3);
    if (FAILED(conv->CopyPixels(nullptr, w * 3, (UINT) rgb.size(), rgb.data()))) goto done;
    ok = true;

done:
    if (conv) conv->Release();
    if (frame) frame->Release();
    if (dec) dec->Release();
    if (stream) stream->Release();
    if (fac) fac->Release();
    if (need_uninit) CoUninitialize();
    return ok;
}

extern "C" {

QV_API QumaVisionCtx * qv_create(const char * llama_dir, const char * mmproj_path, const char * vocab_gguf);
QV_API void qv_destroy(QumaVisionCtx * c);
QV_API int32_t qv_encode_image(QumaVisionCtx * c, const unsigned char * bytes, int32_t len,
                               float ** out_embd, int32_t * out_n_rows);
QV_API void qv_free_embd(float * p);

QV_API QumaVisionCtx * qv_create(const char * llama_dir, const char * mmproj_path, const char * vocab_gguf) {
    if (!llama_dir || !mmproj_path || !vocab_gguf) return nullptr;
    QumaVisionCtx * c = new QumaVisionCtx();
    std::string dir(llama_dir);
    // 注册 llama 目录，使 mtmd/llama 的依赖 DLL（ggml-vulkan 等）在受限搜索策略下可被解析
    {
        wchar_t wdir[MAX_PATH];
        if (MultiByteToWideChar(CP_UTF8, 0, llama_dir, -1, wdir, MAX_PATH) > 0) {
            AddDllDirectory(wdir);
        }
    }
    const DWORD lflags = LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS;
    c->hmtmd  = LoadLibraryExA((dir + "\\mtmd.dll").c_str(), nullptr, lflags);
    c->hllama = LoadLibraryExA((dir + "\\llama.dll").c_str(), nullptr, lflags);
    c->hggml  = LoadLibraryExA((dir + "\\ggml.dll").c_str(), nullptr, lflags);
    if (!c->hmtmd || !c->hllama || !c->hggml) { qv_destroy(c); return nullptr; }

    c->mtmd_init_from_file = sym<decltype(c->mtmd_init_from_file)>(c->hmtmd, "mtmd_init_from_file");
    c->mtmd_free = sym<decltype(c->mtmd_free)>(c->hmtmd, "mtmd_free");
    c->mtmd_context_params_default = sym<decltype(c->mtmd_context_params_default)>(c->hmtmd, "mtmd_context_params_default");
    c->mtmd_bitmap_init = sym<decltype(c->mtmd_bitmap_init)>(c->hmtmd, "mtmd_bitmap_init");
    c->mtmd_bitmap_free = sym<decltype(c->mtmd_bitmap_free)>(c->hmtmd, "mtmd_bitmap_free");
    c->mtmd_input_chunks_init = sym<decltype(c->mtmd_input_chunks_init)>(c->hmtmd, "mtmd_input_chunks_init");
    c->mtmd_input_chunks_free = sym<decltype(c->mtmd_input_chunks_free)>(c->hmtmd, "mtmd_input_chunks_free");
    c->mtmd_input_chunks_size = sym<decltype(c->mtmd_input_chunks_size)>(c->hmtmd, "mtmd_input_chunks_size");
    c->mtmd_input_chunks_get = sym<decltype(c->mtmd_input_chunks_get)>(c->hmtmd, "mtmd_input_chunks_get");
    c->mtmd_input_chunk_get_type = sym<decltype(c->mtmd_input_chunk_get_type)>(c->hmtmd, "mtmd_input_chunk_get_type");
    c->mtmd_input_chunk_get_n_tokens = sym<decltype(c->mtmd_input_chunk_get_n_tokens)>(c->hmtmd, "mtmd_input_chunk_get_n_tokens");
    c->mtmd_input_chunk_get_tokens_image = sym<decltype(c->mtmd_input_chunk_get_tokens_image)>(c->hmtmd, "mtmd_input_chunk_get_tokens_image");
    c->mtmd_image_tokens_get_nx = sym<decltype(c->mtmd_image_tokens_get_nx)>(c->hmtmd, "mtmd_image_tokens_get_nx");
    c->mtmd_image_tokens_get_ny = sym<decltype(c->mtmd_image_tokens_get_ny)>(c->hmtmd, "mtmd_image_tokens_get_ny");
    c->mtmd_image_tokens_get_n_pos = sym<decltype(c->mtmd_image_tokens_get_n_pos)>(c->hmtmd, "mtmd_image_tokens_get_n_pos");
    c->mtmd_image_tokens_get_decoder_pos = sym<decltype(c->mtmd_image_tokens_get_decoder_pos)>(c->hmtmd, "mtmd_image_tokens_get_decoder_pos");
    c->mtmd_bitmap_set_mergeable = sym<decltype(c->mtmd_bitmap_set_mergeable)>(c->hmtmd, "mtmd_bitmap_set_mergeable");
    c->mtmd_bitmap_set_is_video = sym<decltype(c->mtmd_bitmap_set_is_video)>(c->hmtmd, "mtmd_bitmap_set_is_video");
    c->mtmd_tokenize_from_parts = sym<decltype(c->mtmd_tokenize_from_parts)>(c->hmtmd, "mtmd_tokenize_from_parts");
    c->mtmd_tokenize = sym<decltype(c->mtmd_tokenize)>(c->hmtmd, "mtmd_tokenize");
    c->mtmd_encode_chunk = sym<decltype(c->mtmd_encode_chunk)>(c->hmtmd, "mtmd_encode_chunk");
    c->mtmd_get_output_embd = sym<decltype(c->mtmd_get_output_embd)>(c->hmtmd, "mtmd_get_output_embd");
    c->mtmd_default_marker = sym<decltype(c->mtmd_default_marker)>(c->hmtmd, "mtmd_default_marker");

    c->ggml_backend_load_all_from_path = sym<decltype(c->ggml_backend_load_all_from_path)>(c->hggml, "ggml_backend_load_all_from_path");
    c->ggml_backend_dev_by_name = sym<decltype(c->ggml_backend_dev_by_name)>(c->hggml, "ggml_backend_dev_by_name");
    c->ggml_backend_dev_count = sym<decltype(c->ggml_backend_dev_count)>(c->hggml, "ggml_backend_dev_count");
    c->ggml_backend_dev_get = sym<decltype(c->ggml_backend_dev_get)>(c->hggml, "ggml_backend_dev_get");

    c->llama_model_load_from_file = sym<decltype(c->llama_model_load_from_file)>(c->hllama, "llama_model_load_from_file");
    c->llama_model_free = sym<decltype(c->llama_model_free)>(c->hllama, "llama_model_free");
    c->llama_model_default_params = sym<decltype(c->llama_model_default_params)>(c->hllama, "llama_model_default_params");

    if (!c->mtmd_init_from_file || !c->mtmd_tokenize || !c->mtmd_encode_chunk ||
        !c->mtmd_get_output_embd || !c->llama_model_load_from_file ||
        !c->llama_model_default_params || !c->ggml_backend_load_all_from_path) {
        qv_destroy(c);
        return nullptr;
    }

    if (c->ggml_backend_load_all_from_path) c->ggml_backend_load_all_from_path(llama_dir);
    void * mdev = c->ggml_backend_dev_by_name ? c->ggml_backend_dev_by_name("Vulkan0") : nullptr;
    if (!mdev && c->ggml_backend_dev_count && c->ggml_backend_dev_count() > 0) {
        mdev = c->ggml_backend_dev_get(0);
    }

    llama_model_params_stub mp = c->llama_model_default_params();
    mp.vocab_only = true;
    c->vmodel = c->llama_model_load_from_file(vocab_gguf, mp);
    if (!c->vmodel) { qv_destroy(c); return nullptr; }

    mtmd_context_params mparams = c->mtmd_context_params_default();
    mparams.use_gpu = (mdev != nullptr);
    mparams.device = mdev;
    c->mctx = (mtmd_context *) c->mtmd_init_from_file(mmproj_path, c->vmodel, mparams);
    if (!c->mctx) { qv_destroy(c); return nullptr; }

    const char * mk = c->mtmd_default_marker ? c->mtmd_default_marker() : nullptr;
    c->marker = mk ? mk : "<__media__>";
    return c;
}

QV_API void qv_destroy(QumaVisionCtx * c) {
    if (!c) return;
    if (c->mctx && c->mtmd_free) c->mtmd_free(c->mctx);
    if (c->vmodel && c->llama_model_free) c->llama_model_free(c->vmodel);
    if (c->hmtmd)  FreeLibrary(c->hmtmd);
    if (c->hllama) FreeLibrary(c->hllama);
    if (c->hggml)  FreeLibrary(c->hggml);
    delete c;
}

// 返回 0 成功；-1 参数/解码错误；-2 tokenize 错误；-3 编码错误；-4 无图像 chunk
// 与 qv_encode_image 相同，但额外返回视觉 token 网格 (nx, ny)，供 M-RoPE 3D 位置编码使用
QV_API int32_t qv_encode_image_grid(QumaVisionCtx * c, const unsigned char * bytes, int32_t len,
                                    float ** out_embd, int32_t * out_n_rows,
                                    int32_t * out_nx, int32_t * out_ny);

QV_API int32_t qv_encode_image(QumaVisionCtx * c, const unsigned char * bytes, int32_t len,
                               float ** out_embd, int32_t * out_n_rows) {
    int32_t nx = 0, ny = 0;
    return qv_encode_image_grid(c, bytes, len, out_embd, out_n_rows, &nx, &ny);
}

QV_API int32_t qv_encode_image_grid(QumaVisionCtx * c, const unsigned char * bytes, int32_t len,
                                    float ** out_embd, int32_t * out_n_rows,
                                    int32_t * out_nx, int32_t * out_ny) {
    if (out_nx) *out_nx = 0;
    if (out_ny) *out_ny = 0;

    if (!c || !bytes || len <= 0 || !out_embd || !out_n_rows) return -1;
    std::lock_guard<std::mutex> lk(c->mtx);

    std::vector<unsigned char> rgb;
    unsigned w = 0, h = 0;
    if (!decode_image_wic_mem(bytes, (size_t) len, rgb, w, h)) return -1;

    mtmd_bitmap * bmp = c->mtmd_bitmap_init(w, h, rgb.data());
    if (!bmp) return -1;
    mtmd_input_chunks * chunks = c->mtmd_input_chunks_init();
    if (!chunks) { c->mtmd_bitmap_free(bmp); return -1; }

    const mtmd_bitmap * bmps[1] = { bmp };
    mtmd_input_text mtext = { c->marker.c_str(), c->marker.size(), false, false };
    int32_t trc = c->mtmd_tokenize(c->mctx, chunks, &mtext, bmps, 1);
    if (trc != 0) {
        c->mtmd_input_chunks_free(chunks);
        c->mtmd_bitmap_free(bmp);
        return -2;
    }

    int32_t rc = -4;
    int32_t n_vis = 0;
    int32_t real_nx = 0;
    int32_t real_ny = 0;
    std::vector<float> vis;
    size_t n_chunks = c->mtmd_input_chunks_size(chunks);
    for (size_t i = 0; i < n_chunks; ++i) {
        const mtmd_input_chunk * ck = c->mtmd_input_chunks_get(chunks, i);
        if (c->mtmd_input_chunk_get_type(ck) == MTMD_INPUT_CHUNK_TYPE_IMAGE) {
            if (c->mtmd_encode_chunk(c->mctx, ck) != 0) { rc = -3; break; }
            n_vis = (int32_t) c->mtmd_input_chunk_get_n_tokens(ck);
            if (c->mtmd_input_chunk_get_tokens_image && c->mtmd_image_tokens_get_nx && c->mtmd_image_tokens_get_ny) {
                const void * img_tok = c->mtmd_input_chunk_get_tokens_image(ck);
                if (img_tok) {
                    real_nx = c->mtmd_image_tokens_get_nx(img_tok);
                    real_ny = c->mtmd_image_tokens_get_ny(img_tok);
                }
            }
            float * e = c->mtmd_get_output_embd(c->mctx);
            if (!e || n_vis <= 0) { rc = -3; break; }
            vis.assign(e, e + (size_t) n_vis * 2048);
            rc = 0;
            break;
        }
    }
    c->mtmd_input_chunks_free(chunks);
    c->mtmd_bitmap_free(bmp);
    if (rc != 0) return rc;

    // 优先使用 mtmd 返回的真实视觉网格 (nx, ny)；仅在符号缺失时回退到因子分解启发式。
    if (out_nx || out_ny) {
        int32_t nx = real_nx;
        int32_t ny = real_ny;
        if (nx > 0 && ny > 0 && (int64_t) nx * (int64_t) ny != (int64_t) n_vis) {
            // 网格与视觉 token 数不一致，仍以 mtmd 真实网格为准但返回错误避免位置错位
            return -1;
        }
        if (nx <= 0 || ny <= 0) {
            int32_t best_a = 1, best_b = (int32_t) n_vis;
            double best_diff = 1e30;
            for (int32_t a = 1; (int64_t) a * a <= (int64_t) n_vis; ++a) {
                if (n_vis % a != 0) continue;
                int32_t b = (int32_t) n_vis / a;
                double diff = std::fabs((double) b - std::sqrt((double) n_vis));
                if (diff < best_diff) {
                    best_diff = diff;
                    best_a = a;
                    best_b = b;
                }
            }
            nx = (w >= h) ? best_b : best_a;
            ny = (w >= h) ? best_a : best_b;
        }
        if (out_nx) *out_nx = nx;
        if (out_ny) *out_ny = ny;
    }
    float * buf = (float *) malloc((size_t) n_vis * 2048 * sizeof(float));
    if (!buf) return -1;
    memcpy(buf, vis.data(), (size_t) n_vis * 2048 * sizeof(float));
    *out_embd = buf;
    *out_n_rows = n_vis;
    return 0;
}

QV_API void qv_free_embd(float * p) {
    free(p);
}

// 视频帧对编码：将一组 RGB24 帧（同尺寸，偶数帧；mtmd 自动两两时间合并）编码为
// 视觉向量与每行 (t,h,w) 相对 M-RoPE 坐标。返回 0 成功，负值为错误码。
struct QvPart { const mtmd_input_text * text; const mtmd_bitmap * bitmap; };

QV_API int32_t qv_encode_video_pair(QumaVisionCtx * c, const unsigned char * rgb_frames,
                                    int32_t n_frames, int32_t w, int32_t h,
                                    float ** out_embd, int32_t * out_n_rows,
                                    int32_t ** out_pos3);

QV_API int32_t qv_encode_video_pair(QumaVisionCtx * c, const unsigned char * rgb_frames,
                                    int32_t n_frames, int32_t w, int32_t h,
                                    float ** out_embd, int32_t * out_n_rows,
                                    int32_t ** out_pos3) {
    if (out_embd) *out_embd = nullptr;
    if (out_n_rows) *out_n_rows = 0;
    if (!c || !rgb_frames || n_frames <= 0 || w <= 0 || h <= 0 || !out_embd || !out_n_rows || !out_pos3)
        return -1;
    if (!c->mtmd_tokenize_from_parts || !c->mtmd_bitmap_set_mergeable || !c->mtmd_bitmap_set_is_video ||
        !c->mtmd_image_tokens_get_decoder_pos)
        return -9;
    if ((n_frames & 1) != 0)
        return -10;
    std::lock_guard<std::mutex> lk(c->mtx);

    std::vector<mtmd_bitmap *> bmps;
    std::vector<QvPart> parts;
    std::vector<const void *> part_ptrs;
    bmps.reserve(n_frames);
    parts.reserve(n_frames);
    part_ptrs.reserve(n_frames);
    const size_t frame_bytes = (size_t) w * h * 3;
    for (int32_t i = 0; i < n_frames; ++i) {
        mtmd_bitmap * bmp = c->mtmd_bitmap_init((uint32_t) w, (uint32_t) h, rgb_frames + (size_t) i * frame_bytes);
        if (!bmp) {
            for (auto * b : bmps) c->mtmd_bitmap_free(b);
            return -1;
        }
        c->mtmd_bitmap_set_mergeable(bmp, true);
        c->mtmd_bitmap_set_is_video(bmp, true);
        bmps.push_back(bmp);
        parts.push_back(QvPart{nullptr, bmp});
        part_ptrs.push_back(&parts.back());
    }
    mtmd_input_chunks * chunks = c->mtmd_input_chunks_init();
    if (!chunks) {
        for (auto * b : bmps) c->mtmd_bitmap_free(b);
        return -1;
    }
    int32_t trc = c->mtmd_tokenize_from_parts(c->mctx, chunks, part_ptrs.data(), part_ptrs.size(), false);
    std::vector<float> vis;
    std::vector<int32_t> pos3;
    int32_t rc = -4;
    if (trc == 0) {
        size_t n_chunks = c->mtmd_input_chunks_size(chunks);
        for (size_t i = 0; i < n_chunks; ++i) {
            const mtmd_input_chunk * ck = c->mtmd_input_chunks_get(chunks, i);
            if (c->mtmd_input_chunk_get_type(ck) != MTMD_INPUT_CHUNK_TYPE_IMAGE) continue;
            if (c->mtmd_encode_chunk(c->mctx, ck) != 0) { rc = -3; break; }
            int32_t n_vis = (int32_t) c->mtmd_input_chunk_get_n_tokens(ck);
            const void * img = c->mtmd_input_chunk_get_tokens_image(ck);
            float * e = c->mtmd_get_output_embd(c->mctx);
            if (!e || n_vis <= 0 || !img) { rc = -3; break; }
            vis.insert(vis.end(), e, e + (size_t) n_vis * 2048);
            for (int32_t j = 0; j < n_vis; ++j) {
                auto p = c->mtmd_image_tokens_get_decoder_pos(img, 0, (size_t) j);
                pos3.push_back((int32_t) p.t);
                pos3.push_back((int32_t) p.y); // H (行)
                pos3.push_back((int32_t) p.x); // W (列)
            }
            rc = 0;
        }
    } else {
        rc = -2;
    }
    c->mtmd_input_chunks_free(chunks);
    for (auto * b : bmps) c->mtmd_bitmap_free(b);
    if (rc != 0) return rc;

    float * buf = (float *) malloc(vis.size() * sizeof(float));
    int32_t * pbuf = (int32_t *) malloc(pos3.size() * sizeof(int32_t));
    if (!buf || !pbuf) { free(buf); free(pbuf); return -1; }
    memcpy(buf, vis.data(), vis.size() * sizeof(float));
    memcpy(pbuf, pos3.data(), pos3.size() * sizeof(int32_t));
    *out_embd = buf;
    *out_n_rows = (int32_t) (vis.size() / 2048);
    *out_pos3 = pbuf;
    return 0;
}

QV_API void qv_free_pos3(int32_t * p) {
    free(p);
}

} // extern "C"
