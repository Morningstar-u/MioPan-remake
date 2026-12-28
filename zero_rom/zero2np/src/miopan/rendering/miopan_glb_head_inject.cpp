#include "miopan_glb_head_inject.h"

#include "../io/miopan_android_paths.h"
#include "../io/miopan_paths.h"

#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>

#include <cglm/cglm.h>
#include <imgui.h>

#define CGLTF_IMPLEMENTATION
#include <cgltf.h>

#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace
{

constexpr float kPi = 3.14159265358979323846f;

struct GlbVertex
{
    float pos[3];
    float norm[3];
    float uv[2];
};

struct GlbVsUniforms
{
    float model[16];
    float view_proj[16];
    float normal_matrix[16];
};

struct GlbPsUniforms
{
    float base_color_factor[4];
    float alpha_params[4];
    float moon_dir[4];
    float moon_color[4];
    float ambient_sky[4];
    float ambient_ground[4];
    float flash_pos[4];
    float flash_dir[4];
    float flash_color[4];
    float fog_color[4];
};
struct CpuTexture
{
    int width = 0;
    int height = 0;
    std::vector<unsigned char> rgba;
};

struct GpuTexture
{
    SDL_GPUTexture *tex = nullptr;
    int width = 0;
    int height = 0;
};

struct GlbSubmesh
{
    std::vector<GlbVertex> vertices;
    std::vector<uint32_t> indices;
    float base_color[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    int alpha_mode = 0;      /* 0 opaque, 1 mask, 2 blend */
    float alpha_cutoff = 0.5f;
    int texture_index = -1;  /* index into Model::textures, or -1 */
    SDL_GPUBuffer *vbo = nullptr;
    SDL_GPUBuffer *ibo = nullptr;
    uint32_t index_count = 0;
};

struct GlbModel
{
    std::vector<CpuTexture> cpu_textures;
    std::vector<GpuTexture> gpu_textures;
    std::vector<GlbSubmesh> submeshes;
    bool loaded = false;
    bool gpu_dirty = false;
};

SDL_GPUDevice *g_device = nullptr;
SDL_GPUShader *g_vs = nullptr;
SDL_GPUShader *g_ps = nullptr;
SDL_GPUGraphicsPipeline *g_pipe_opaque = nullptr;
SDL_GPUGraphicsPipeline *g_pipe_blend = nullptr;
SDL_GPUSampler *g_sampler = nullptr;
SDL_GPUTexture *g_white_tex = nullptr;
bool g_white_uploaded = false;
bool g_reload_requested = false;

GlbModel g_models[MIOPAN_GLB_CHAR_COUNT];
MioPan_GlbHeadTransform g_transforms[MIOPAN_GLB_CHAR_COUNT];

const char *const kModelFilenames[MIOPAN_GLB_CHAR_COUNT] = {
    "mio_head.glb",
    "mayu_head.glb",
};
void InitDefaultTransforms()
{
    for (int i = 0; i < MIOPAN_GLB_CHAR_COUNT; ++i)
    {
        MioPan_GlbHeadTransform &t = g_transforms[i];
        t.enabled = 1;
        t.suppress_ps2_head = 1;
        t.scale = 1.0f;
        t.offset[0] = 0.0f;
        t.offset[1] = 0.0f;
        t.offset[2] = 0.0f;
        t.rot_deg[0] = 0.0f;
        t.rot_deg[1] = 0.0f;
        t.rot_deg[2] = 0.0f;
    }
}

void ReleaseGpuModel(GlbModel &model)
{
    if (g_device != nullptr)
    {
        for (GlbSubmesh &sub : model.submeshes)
        {
            if (sub.vbo != nullptr)
            {
                SDL_ReleaseGPUBuffer(g_device, sub.vbo);
                sub.vbo = nullptr;
            }
            if (sub.ibo != nullptr)
            {
                SDL_ReleaseGPUBuffer(g_device, sub.ibo);
                sub.ibo = nullptr;
            }
        }
        for (GpuTexture &tex : model.gpu_textures)
        {
            if (tex.tex != nullptr)
            {
                SDL_ReleaseGPUTexture(g_device, tex.tex);
                tex.tex = nullptr;
            }
        }
    }
    model.gpu_textures.clear();
    model.submeshes.clear();
    model.cpu_textures.clear();
    model.loaded = false;
    model.gpu_dirty = false;
}
SDL_GPUShader *LoadShaderFile(const char *stem, SDL_GPUShaderStage stage,
                              uint32_t num_samplers, uint32_t num_uniforms)
{
    const SDL_GPUShaderFormat supported = SDL_GetGPUShaderFormats(g_device);
    const char *dir = nullptr;
    const char *ext = nullptr;
    SDL_GPUShaderFormat fmt = SDL_GPU_SHADERFORMAT_INVALID;
    const char *entry = "main";

    if ((supported & SDL_GPU_SHADERFORMAT_SPIRV) != 0)
    {
        dir = "spirv";
        ext = "spv";
        fmt = SDL_GPU_SHADERFORMAT_SPIRV;
    }
    else if ((supported & SDL_GPU_SHADERFORMAT_DXIL) != 0)
    {
        dir = "dxil";
        ext = "dxil";
        fmt = SDL_GPU_SHADERFORMAT_DXIL;
    }
    else if ((supported & SDL_GPU_SHADERFORMAT_MSL) != 0)
    {
        dir = "msl";
        ext = "msl";
        fmt = SDL_GPU_SHADERFORMAT_MSL;
        entry = "main0";
    }
    else
    {
        return nullptr;
    }

    char rel[256];
    std::snprintf(rel, sizeof(rel), "resources/shaders/%s/%s.%s", dir, stem, ext);
    char resolved[1024];
    if (MioPan_PathResolveAsset(rel, resolved, sizeof(resolved)) == 0)
    {
        SDL_Log("MioPan glb-head: missing shader %s", rel);
        return nullptr;
    }
    size_t code_size = 0;
    void *code = SDL_LoadFile(resolved, &code_size);
    if (code == nullptr || code_size == 0)
    {
        if (code != nullptr)
        {
            SDL_free(code);
        }
        return nullptr;
    }
    SDL_GPUShaderCreateInfo info{};
    info.code_size = code_size;
    info.code = static_cast<const Uint8 *>(code);
    info.entrypoint = entry;
    info.format = fmt;
    info.stage = stage;
    info.num_samplers = num_samplers;
    info.num_uniform_buffers = num_uniforms;
    SDL_GPUShader *shader = SDL_CreateGPUShader(g_device, &info);
    SDL_free(code);
    return shader;
}
SDL_GPUGraphicsPipeline *CreateHeadPipeline(SDL_GPUTextureFormat color_format,
                                            SDL_GPUTextureFormat depth_format,
                                            bool enable_blend)
{
    SDL_GPUVertexBufferDescription vb_desc{};
    vb_desc.slot = 0;
    vb_desc.pitch = sizeof(GlbVertex);
    vb_desc.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;

    SDL_GPUVertexAttribute attrs[3]{};
    attrs[0].location = 0;
    attrs[0].buffer_slot = 0;
    attrs[0].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3;
    attrs[0].offset = static_cast<Uint32>(offsetof(GlbVertex, pos));
    attrs[1].location = 1;
    attrs[1].buffer_slot = 0;
    attrs[1].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3;
    attrs[1].offset = static_cast<Uint32>(offsetof(GlbVertex, norm));
    attrs[2].location = 2;
    attrs[2].buffer_slot = 0;
    attrs[2].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2;
    attrs[2].offset = static_cast<Uint32>(offsetof(GlbVertex, uv));

    SDL_GPUColorTargetBlendState blend{};
    blend.enable_blend = enable_blend;
    blend.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    blend.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    blend.color_blend_op = SDL_GPU_BLENDOP_ADD;
    blend.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    blend.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    blend.alpha_blend_op = SDL_GPU_BLENDOP_ADD;

    SDL_GPUColorTargetDescription color_desc{};
    color_desc.format = color_format;
    color_desc.blend_state = blend;

    SDL_GPUGraphicsPipelineTargetInfo target{};
    target.color_target_descriptions = &color_desc;
    target.num_color_targets = 1;
    target.depth_stencil_format = depth_format;
    target.has_depth_stencil_target = (depth_format != SDL_GPU_TEXTUREFORMAT_INVALID);

    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = g_vs;
    info.fragment_shader = g_ps;
    info.vertex_input_state.vertex_buffer_descriptions = &vb_desc;
    info.vertex_input_state.num_vertex_buffers = 1;
    info.vertex_input_state.vertex_attributes = attrs;
    info.vertex_input_state.num_vertex_attributes = 3;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    info.rasterizer_state.cull_mode = enable_blend
                                          ? SDL_GPU_CULLMODE_NONE
                                          : SDL_GPU_CULLMODE_BACK;
    info.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    info.depth_stencil_state.enable_depth_test = true;
    info.depth_stencil_state.enable_depth_write = !enable_blend;
    info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL;
    info.target_info = target;
    return SDL_CreateGPUGraphicsPipeline(g_device, &info);
}
bool DecodeCgltfImage(const cgltf_image *image, CpuTexture &out_tex)
{
    if (image == nullptr || image->buffer_view == nullptr)
    {
        return false;
    }
    const cgltf_buffer_view *bv = image->buffer_view;
    if (bv->buffer == nullptr || bv->buffer->data == nullptr || bv->size == 0)
    {
        return false;
    }
    const auto *src = static_cast<const stbi_uc *>(bv->buffer->data) + bv->offset;
    int w = 0;
    int h = 0;
    int ch = 0;
    unsigned char *rgba = stbi_load_from_memory(
        src, static_cast<int>(bv->size), &w, &h, &ch, 4);
    if (rgba == nullptr || w <= 0 || h <= 0)
    {
        if (rgba != nullptr)
        {
            stbi_image_free(rgba);
        }
        return false;
    }
    out_tex.width = w;
    out_tex.height = h;
    const size_t total = static_cast<size_t>(w) * static_cast<size_t>(h) * 4u;
    out_tex.rgba.assign(rgba, rgba + total);
    stbi_image_free(rgba);
    return true;
}

void ComputeNodeWorldMatrix(const cgltf_node *node, mat4 out_world)
{
    mat4 local;
    cgltf_node_transform_local(node, &local[0][0]);
    if (node->parent != nullptr)
    {
        mat4 parent_world;
        ComputeNodeWorldMatrix(node->parent, parent_world);
        glm_mat4_mul(parent_world, local, out_world);
    }
    else
    {
        glm_mat4_copy(local, out_world);
    }
}
void AppendPrimitive(const cgltf_data *data,
                     const cgltf_primitive &prim,
                     const mat4 node_world,
                     GlbModel &model)
{
    if (prim.type != cgltf_primitive_type_triangles)
    {
        return;
    }
    const cgltf_accessor *pos_acc = nullptr;
    const cgltf_accessor *norm_acc = nullptr;
    const cgltf_accessor *uv_acc = nullptr;
    for (size_t a = 0; a < prim.attributes_count; ++a)
    {
        const cgltf_attribute &attr = prim.attributes[a];
        if (attr.type == cgltf_attribute_type_position)
        {
            pos_acc = attr.data;
        }
        else if (attr.type == cgltf_attribute_type_normal)
        {
            norm_acc = attr.data;
        }
        else if (attr.type == cgltf_attribute_type_texcoord && attr.index == 0)
        {
            uv_acc = attr.data;
        }
    }
    if (pos_acc == nullptr || pos_acc->count == 0)
    {
        return;
    }

    mat3 nrm_mat;
    glm_mat4_pick3(const_cast<vec4 *>(node_world), nrm_mat);
    glm_mat3_inv(nrm_mat, nrm_mat);
    glm_mat3_transpose(nrm_mat);

    GlbSubmesh sub;
    sub.vertices.resize(pos_acc->count);
    for (size_t v = 0; v < pos_acc->count; ++v)
    {
        float p[3] = {0.0f, 0.0f, 0.0f};
        float n[3] = {0.0f, 1.0f, 0.0f};
        float t[2] = {0.0f, 0.0f};
        cgltf_accessor_read_float(pos_acc, v, p, 3);
        if (norm_acc != nullptr)
        {
            cgltf_accessor_read_float(norm_acc, v, n, 3);
        }
        if (uv_acc != nullptr)
        {
            cgltf_accessor_read_float(uv_acc, v, t, 2);
        }
        vec4 pw = {p[0], p[1], p[2], 1.0f};
        glm_mat4_mulv(const_cast<vec4 *>(node_world), pw, pw);
        vec3 nw = {n[0], n[1], n[2]};
        glm_mat3_mulv(nrm_mat, nw, nw);
        glm_vec3_normalize(nw);
        sub.vertices[v].pos[0] = pw[0];
        sub.vertices[v].pos[1] = pw[1];
        sub.vertices[v].pos[2] = pw[2];
        sub.vertices[v].norm[0] = nw[0];
        sub.vertices[v].norm[1] = nw[1];
        sub.vertices[v].norm[2] = nw[2];
        sub.vertices[v].uv[0] = t[0];
        sub.vertices[v].uv[1] = t[1];
    }
  if (prim.indices != nullptr)
    {
        sub.indices.resize(prim.indices->count);
        for (size_t i = 0; i < prim.indices->count; ++i)
        {
            sub.indices[i] = static_cast<uint32_t>(
                cgltf_accessor_read_index(prim.indices, i));
        }
    }
    else
    {
        sub.indices.resize(pos_acc->count);
        for (size_t i = 0; i < pos_acc->count; ++i)
        {
            sub.indices[i] = static_cast<uint32_t>(i);
        }
    }
    sub.index_count = static_cast<uint32_t>(sub.indices.size());

    if (prim.material != nullptr)
    {
        const cgltf_material *mat = prim.material;
        if (mat->has_pbr_metallic_roughness)
        {
            const cgltf_pbr_metallic_roughness &pbr = mat->pbr_metallic_roughness;
            std::memcpy(sub.base_color, pbr.base_color_factor, sizeof(sub.base_color));
            if (pbr.base_color_texture.texture != nullptr &&
                pbr.base_color_texture.texture->image != nullptr)
            {
                const cgltf_image *img = pbr.base_color_texture.texture->image;
                const ptrdiff_t idx = img - data->images;
                if (idx >= 0 && static_cast<size_t>(idx) < model.cpu_textures.size())
                {
                    sub.texture_index = static_cast<int>(idx);
                }
            }
        }
        if (mat->alpha_mode == cgltf_alpha_mode_mask)
        {
            sub.alpha_mode = 1;
            sub.alpha_cutoff = mat->alpha_cutoff;
        }
        else if (mat->alpha_mode == cgltf_alpha_mode_blend)
        {
            sub.alpha_mode = 2;
        }
    }
    model.submeshes.push_back(std::move(sub));
}
void LoadGlbCharacter(int character_id)
{
    GlbModel &model = g_models[character_id];
    ReleaseGpuModel(model);

    char path[1024];
    if (MioPan_StorageJoin(MioPan_StorageModelsDir(),
                           kModelFilenames[character_id],
                           path,
                           sizeof(path)) == 0)
    {
        return;
    }

    size_t file_size = 0;
    void *file_data = SDL_LoadFile(path, &file_size);
    if (file_data == nullptr || file_size == 0)
    {
        if (file_data != nullptr)
        {
            SDL_free(file_data);
        }
        return;
    }

    cgltf_options options{};
    cgltf_data *data = nullptr;
    cgltf_result res = cgltf_parse(&options, file_data, file_size, &data);
    if (res == cgltf_result_success)
    {
        res = cgltf_load_buffers(&options, data, nullptr);
    }
    if (res != cgltf_result_success || data == nullptr)
    {
        if (data != nullptr)
        {
            cgltf_free(data);
        }
        SDL_free(file_data);
        SDL_Log("MioPan glb-head: failed to parse %s", path);
        return;
    }

    model.cpu_textures.resize(data->images_count);
    for (size_t i = 0; i < data->images_count; ++i)
    {
        DecodeCgltfImage(&data->images[i], model.cpu_textures[i]);
    }

    for (size_t n = 0; n < data->nodes_count; ++n)
    {
        const cgltf_node *node = &data->nodes[n];
        if (node->mesh == nullptr)
        {
            continue;
        }
        mat4 world;
        ComputeNodeWorldMatrix(node, world);
        for (size_t p = 0; p < node->mesh->primitives_count; ++p)
        {
            AppendPrimitive(data, node->mesh->primitives[p], world, model);
        }
    }

    cgltf_free(data);
    SDL_free(file_data);
    model.loaded = !model.submeshes.empty();
    model.gpu_dirty = model.loaded;
    SDL_Log("MioPan glb-head: loaded %s (%zu submesh(es), %zu image(s))",
            path, model.submeshes.size(), model.cpu_textures.size());
}
bool UploadBufferBytes(SDL_GPUBufferUsageFlags usage,
                       const void *bytes,
                       size_t size,
                       SDL_GPUCopyPass *copy_pass,
                       SDL_GPUBuffer **out_buf)
{
    SDL_GPUBufferCreateInfo binfo{};
    binfo.usage = usage;
    binfo.size = static_cast<Uint32>(size);
    SDL_GPUBuffer *buf = SDL_CreateGPUBuffer(g_device, &binfo);
    if (buf == nullptr)
    {
        return false;
    }
    SDL_GPUTransferBufferCreateInfo tinfo{};
    tinfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tinfo.size = static_cast<Uint32>(size);
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(g_device, &tinfo);
    void *mapped = tb ? SDL_MapGPUTransferBuffer(g_device, tb, false) : nullptr;
    if (mapped == nullptr)
    {
        if (tb != nullptr)
        {
            SDL_ReleaseGPUTransferBuffer(g_device, tb);
        }
        SDL_ReleaseGPUBuffer(g_device, buf);
        return false;
    }
    std::memcpy(mapped, bytes, size);
    SDL_UnmapGPUTransferBuffer(g_device, tb);
    SDL_GPUTransferBufferLocation src{tb, 0};
    SDL_GPUBufferRegion dst{buf, 0, static_cast<Uint32>(size)};
    SDL_UploadToGPUBuffer(copy_pass, &src, &dst, false);
    SDL_ReleaseGPUTransferBuffer(g_device, tb);
    *out_buf = buf;
    return true;
}

bool UploadTextureRgba(const unsigned char *rgba,
                       int w,
                       int h,
                       SDL_GPUCopyPass *copy_pass,
                       SDL_GPUTexture **out_tex)
{
    SDL_GPUTextureCreateInfo tinfo{};
    tinfo.type = SDL_GPU_TEXTURETYPE_2D;
    tinfo.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    tinfo.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    tinfo.width = static_cast<Uint32>(w);
    tinfo.height = static_cast<Uint32>(h);
    tinfo.layer_count_or_depth = 1;
    tinfo.num_levels = 1;
    SDL_GPUTexture *tex = SDL_CreateGPUTexture(g_device, &tinfo);
    if (tex == nullptr)
    {
        return false;
    }
    const Uint32 bytes = static_cast<Uint32>(w) * static_cast<Uint32>(h) * 4u;
    SDL_GPUTransferBufferCreateInfo tbinfo{};
    tbinfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tbinfo.size = bytes;
    SDL_GPUTransferBuffer *tb = SDL_CreateGPUTransferBuffer(g_device, &tbinfo);
    void *mapped = tb ? SDL_MapGPUTransferBuffer(g_device, tb, false) : nullptr;
    if (mapped == nullptr)
    {
        if (tb != nullptr)
        {
            SDL_ReleaseGPUTransferBuffer(g_device, tb);
        }
        SDL_ReleaseGPUTexture(g_device, tex);
        return false;
    }
    std::memcpy(mapped, rgba, bytes);
    SDL_UnmapGPUTransferBuffer(g_device, tb);
    SDL_GPUTextureTransferInfo src{};
    src.transfer_buffer = tb;
    SDL_GPUTextureRegion dst{};
    dst.texture = tex;
    dst.w = static_cast<Uint32>(w);
    dst.h = static_cast<Uint32>(h);
    dst.d = 1;
    SDL_UploadToGPUTexture(copy_pass, &src, &dst, false);
    SDL_ReleaseGPUTransferBuffer(g_device, tb);
    *out_tex = tex;
    return true;
}
void BuildFinalModelMatrix(const float neck_world_4x4[16],
                           const MioPan_GlbHeadTransform &t,
                           mat4 out_model,
                           mat4 out_normal)
{
    mat4 neck;
    std::memcpy(&neck[0][0], neck_world_4x4, sizeof(float) * 16u);
    mat4 offset;
    glm_mat4_identity(offset);
    vec3 tr = {t.offset[0], t.offset[1], t.offset[2]};
    glm_translate(offset, tr);
    glm_rotate_y(offset, t.rot_deg[1] * (kPi / 180.0f), offset);
    glm_rotate_x(offset, t.rot_deg[0] * (kPi / 180.0f), offset);
    glm_rotate_z(offset, t.rot_deg[2] * (kPi / 180.0f), offset);
    vec3 sc = {t.scale, t.scale, t.scale};
    glm_scale(offset, sc);

    glm_mat4_mul(neck, offset, out_model);

    mat3 nrm3;
    glm_mat4_pick3(out_model, nrm3);
    glm_mat3_inv(nrm3, nrm3);
    glm_mat3_transpose(nrm3);
    glm_mat4_identity(out_normal);
    glm_mat4_ins3(nrm3, out_normal);
}

void DrawSubmeshList(SDL_GPUCommandBuffer *cmd,
                     SDL_GPURenderPass *pass,
                     const GlbModel &model,
                     SDL_GPUGraphicsPipeline *pipe,
                     const GlbVsUniforms &vsu,
                     GlbPsUniforms &psu,
                     bool blend_pass)
{
    SDL_BindGPUGraphicsPipeline(pass, pipe);
    SDL_PushGPUVertexUniformData(cmd, 0, &vsu, sizeof(vsu));

    for (const GlbSubmesh &sub : model.submeshes)
    {
        const bool is_blend = (sub.alpha_mode == 2);
        if (is_blend != blend_pass || sub.vbo == nullptr || sub.ibo == nullptr)
        {
            continue;
        }
        std::memcpy(psu.base_color_factor, sub.base_color, sizeof(sub.base_color));
        psu.alpha_params[0] = static_cast<float>(sub.alpha_mode);
        psu.alpha_params[1] = sub.alpha_cutoff;
        psu.alpha_params[2] = 0.35f;
        psu.alpha_params[3] = 0.0f;
        SDL_PushGPUFragmentUniformData(cmd, 0, &psu, sizeof(psu));

        SDL_GPUTexture *tex = g_white_tex;
        if (sub.texture_index >= 0 &&
            static_cast<size_t>(sub.texture_index) < model.gpu_textures.size() &&
            model.gpu_textures[sub.texture_index].tex != nullptr)
        {
            tex = model.gpu_textures[sub.texture_index].tex;
        }
        SDL_GPUTextureSamplerBinding tex_bind{tex, g_sampler};
        SDL_BindGPUFragmentSamplers(pass, 0, &tex_bind, 1);

        SDL_GPUBufferBinding vb_bind{sub.vbo, 0};
        SDL_BindGPUVertexBuffers(pass, 0, &vb_bind, 1);
        SDL_GPUBufferBinding ib_bind{sub.ibo, 0};
        SDL_BindGPUIndexBuffer(pass, &ib_bind, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(pass, sub.index_count, 1, 0, 0, 0);
    }
}

} // namespace
extern "C" {

int MioPan_GlbHeadInit(SDL_GPUDevice *device,
                       SDL_GPUTextureFormat color_format,
                       SDL_GPUTextureFormat depth_format)
{
    MioPan_GlbHeadShutdown();
    InitDefaultTransforms();
    if (device == nullptr)
    {
        return 0;
    }
    g_device = device;
    g_vs = LoadShaderFile("miopan_glb_head.vert", SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
    g_ps = LoadShaderFile("miopan_glb_head.frag", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
    if (g_vs == nullptr || g_ps == nullptr)
    {
        MioPan_GlbHeadShutdown();
        return 0;
    }
    g_pipe_opaque = CreateHeadPipeline(color_format, depth_format, false);
    g_pipe_blend = CreateHeadPipeline(color_format, depth_format, true);
    SDL_GPUSamplerCreateInfo sinfo{};
    sinfo.min_filter = SDL_GPU_FILTER_LINEAR;
    sinfo.mag_filter = SDL_GPU_FILTER_LINEAR;
    sinfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
    sinfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    sinfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    sinfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    g_sampler = SDL_CreateGPUSampler(g_device, &sinfo);
    if (g_pipe_opaque == nullptr || g_pipe_blend == nullptr || g_sampler == nullptr)
    {
        MioPan_GlbHeadShutdown();
        return 0;
    }

    MioPan_StorageEnsureLayout();
    for (int i = 0; i < MIOPAN_GLB_CHAR_COUNT; ++i)
    {
        LoadGlbCharacter(i);
    }
    return 1;
}

void MioPan_GlbHeadShutdown(void)
{
    for (int i = 0; i < MIOPAN_GLB_CHAR_COUNT; ++i)
    {
        ReleaseGpuModel(g_models[i]);
    }
    if (g_device != nullptr)
    {
        if (g_white_tex != nullptr)
        {
            SDL_ReleaseGPUTexture(g_device, g_white_tex);
        }
        if (g_sampler != nullptr)
        {
            SDL_ReleaseGPUSampler(g_device, g_sampler);
        }
        if (g_pipe_blend != nullptr)
        {
            SDL_ReleaseGPUGraphicsPipeline(g_device, g_pipe_blend);
        }
        if (g_pipe_opaque != nullptr)
        {
            SDL_ReleaseGPUGraphicsPipeline(g_device, g_pipe_opaque);
        }
        if (g_ps != nullptr)
        {
            SDL_ReleaseGPUShader(g_device, g_ps);
        }
        if (g_vs != nullptr)
        {
            SDL_ReleaseGPUShader(g_device, g_vs);
        }
    }
    g_white_tex = nullptr;
    g_white_uploaded = false;
    g_sampler = nullptr;
    g_pipe_blend = nullptr;
    g_pipe_opaque = nullptr;
    g_ps = nullptr;
    g_vs = nullptr;
    g_device = nullptr;
}
void MioPan_GlbHeadReload(void)
{
    g_reload_requested = true;
}

int MioPan_GlbHeadIsLoaded(int character_id)
{
    if (character_id < 0 || character_id >= MIOPAN_GLB_CHAR_COUNT)
    {
        return 0;
    }
    return g_models[character_id].loaded ? 1 : 0;
}

int MioPan_GlbHeadShouldSuppressPs2(int character_id)
{
    if (character_id < 0 || character_id >= MIOPAN_GLB_CHAR_COUNT)
    {
        return 0;
    }
    const GlbModel &m = g_models[character_id];
    const MioPan_GlbHeadTransform &t = g_transforms[character_id];
    return (m.loaded && t.enabled && t.suppress_ps2_head) ? 1 : 0;
}

void MioPan_GlbHeadSetTransform(int character_id,
                                const MioPan_GlbHeadTransform *in_transform)
{
    if (character_id >= 0 && character_id < MIOPAN_GLB_CHAR_COUNT &&
        in_transform != nullptr)
    {
        g_transforms[character_id] = *in_transform;
    }
}

void MioPan_GlbHeadGetTransform(int character_id,
                                MioPan_GlbHeadTransform *out_transform)
{
    if (character_id >= 0 && character_id < MIOPAN_GLB_CHAR_COUNT &&
        out_transform != nullptr)
    {
        *out_transform = g_transforms[character_id];
    }
}

void MioPan_GlbHeadPrepareFrame(SDL_GPUCommandBuffer *cmd)
{
    if (g_device == nullptr || cmd == nullptr)
    {
        return;
    }
    if (g_reload_requested)
    {
        g_reload_requested = false;
        for (int i = 0; i < MIOPAN_GLB_CHAR_COUNT; ++i)
        {
            LoadGlbCharacter(i);
        }
    }
    bool need_copy = !g_white_uploaded;
    for (int i = 0; i < MIOPAN_GLB_CHAR_COUNT; ++i)
    {
        need_copy = need_copy || g_models[i].gpu_dirty;
    }
    if (!need_copy)
    {
        return;
    }

    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
    if (copy == nullptr)
    {
        return;
    }
    if (!g_white_uploaded)
    {
        const unsigned char white[4] = {255, 255, 255, 255};
        g_white_uploaded = UploadTextureRgba(white, 1, 1, copy, &g_white_tex);
    }
    for (int i = 0; i < MIOPAN_GLB_CHAR_COUNT; ++i)
    {
        GlbModel &model = g_models[i];
        if (!model.gpu_dirty)
        {
            continue;
        }
        model.gpu_textures.resize(model.cpu_textures.size());
        for (size_t t = 0; t < model.cpu_textures.size(); ++t)
        {
            const CpuTexture &ct = model.cpu_textures[t];
            if (ct.width > 0 && ct.height > 0 && !ct.rgba.empty())
            {
                UploadTextureRgba(ct.rgba.data(), ct.width, ct.height,
                                  copy, &model.gpu_textures[t].tex);
                model.gpu_textures[t].width = ct.width;
                model.gpu_textures[t].height = ct.height;
            }
        }
        for (GlbSubmesh &sub : model.submeshes)
        {
            if (!sub.vertices.empty() && !sub.indices.empty())
            {
                UploadBufferBytes(SDL_GPU_BUFFERUSAGE_VERTEX,
                                  sub.vertices.data(),
                                  sub.vertices.size() * sizeof(GlbVertex),
                                  copy, &sub.vbo);
                UploadBufferBytes(SDL_GPU_BUFFERUSAGE_INDEX,
                                  sub.indices.data(),
                                  sub.indices.size() * sizeof(uint32_t),
                                  copy, &sub.ibo);
            }
        }
        model.gpu_dirty = false;
    }
    SDL_EndGPUCopyPass(copy);
}
void MioPan_GlbHeadRender(SDL_GPUCommandBuffer *cmd,
                          SDL_GPURenderPass *pass,
                          int character_id,
                          const float neck_world_4x4[16],
                          const float view_proj_4x4[16],
                          const MioPan_GlbHeadLighting *lighting)
{
    if (cmd == nullptr || pass == nullptr || neck_world_4x4 == nullptr ||
        view_proj_4x4 == nullptr || g_pipe_opaque == nullptr ||
        g_white_tex == nullptr || character_id < 0 ||
        character_id >= MIOPAN_GLB_CHAR_COUNT)
    {
        return;
    }
    const GlbModel &model = g_models[character_id];
    const MioPan_GlbHeadTransform &t = g_transforms[character_id];
    if (!model.loaded || model.gpu_dirty || !t.enabled)
    {
        return;
    }

    mat4 model_mat;
    mat4 norm_mat;
    BuildFinalModelMatrix(neck_world_4x4, t, model_mat, norm_mat);

    GlbVsUniforms vsu{};
    std::memcpy(vsu.model, &model_mat[0][0], sizeof(vsu.model));
    std::memcpy(vsu.view_proj, view_proj_4x4, sizeof(vsu.view_proj));
    std::memcpy(vsu.normal_matrix, &norm_mat[0][0], sizeof(vsu.normal_matrix));

    GlbPsUniforms psu{};
    if (lighting != nullptr)
    {
        std::memcpy(psu.moon_dir, lighting->moon_dir, 12);
        psu.moon_dir[3] = lighting->moon_intensity;
        std::memcpy(psu.moon_color, lighting->moon_color, 12);
        std::memcpy(psu.ambient_sky, lighting->ambient_sky, 12);
        psu.ambient_sky[3] = lighting->ambient_intensity;
        std::memcpy(psu.ambient_ground, lighting->ambient_ground, 12);
        std::memcpy(psu.flash_pos, lighting->flash_pos, 12);
        psu.flash_pos[3] = lighting->flash_intensity;
        std::memcpy(psu.flash_dir, lighting->flash_dir, 12);
        psu.flash_dir[3] = std::cos(28.0f * (kPi / 180.0f));
        std::memcpy(psu.flash_color, lighting->flash_color, 12);
        psu.flash_color[3] = std::cos(11.0f * (kPi / 180.0f));
        std::memcpy(psu.fog_color, lighting->fog_color, 12);
        psu.fog_color[3] = lighting->fog_density;
    }
    else
    {
        psu.moon_dir[1] = 1.0f;
        psu.moon_dir[3] = 0.65f;
        psu.moon_color[0] = 0.72f;
        psu.moon_color[1] = 0.80f;
        psu.moon_color[2] = 0.95f;
        psu.ambient_sky[0] = 0.031f;
        psu.ambient_sky[1] = 0.067f;
        psu.ambient_sky[2] = 0.118f;
        psu.ambient_sky[3] = 0.06f;
        psu.ambient_ground[0] = 0.016f;
        psu.ambient_ground[1] = 0.024f;
        psu.ambient_ground[2] = 0.039f;
    }

    DrawSubmeshList(cmd, pass, model, g_pipe_opaque, vsu, psu, false);
    DrawSubmeshList(cmd, pass, model, g_pipe_blend, vsu, psu, true);
}

} // extern "C"
namespace MioPanGlbHead
{

void DrawImGuiControls()
{
    static const char *const kLabels[MIOPAN_GLB_CHAR_COUNT] = {
        "Mio (models/mio_head.glb)",
        "Mayu (models/mayu_head.glb)",
    };
    for (int i = 0; i < MIOPAN_GLB_CHAR_COUNT; ++i)
    {
        ImGui::PushID(i);
        if (ImGui::TreeNode(kLabels[i]))
        {
            ImGui::TextDisabled("Status: %s",
                                g_models[i].loaded ? "Loaded" : "Not found");
            bool en = g_transforms[i].enabled != 0;
            if (ImGui::Checkbox("Enable Head Injection", &en))
            {
                g_transforms[i].enabled = en ? 1 : 0;
            }
            bool sup = g_transforms[i].suppress_ps2_head != 0;
            if (ImGui::Checkbox("Suppress PS2 Head/Hair", &sup))
            {
                g_transforms[i].suppress_ps2_head = sup ? 1 : 0;
            }
            ImGui::SliderFloat("Scale", &g_transforms[i].scale, 0.1f, 50.0f, "%.3f");
            ImGui::SliderFloat3("Offset X/Y/Z", g_transforms[i].offset, -200.0f, 200.0f, "%.2f");
            ImGui::SliderFloat3("Pitch/Yaw/Roll", g_transforms[i].rot_deg, -180.0f, 180.0f, "%.1f deg");
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    if (ImGui::Button("Reload GLB Models"))
    {
        MioPan_GlbHeadReload();
    }
    ImGui::TextDisabled("Models folder: %s", MioPan_StorageModelsDir());
}

} // namespace MioPanGlbHead
