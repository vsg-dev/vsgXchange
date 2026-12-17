/* <editor-fold desc="MIT License">

Copyright(c) 2025 Robert Osfield

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of
the Software, and to permit persons to whom the Software is furnished to do so,
subject to the following conditions:

The above copyright notice and this permission notice shimages be included in images
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS
FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

</editor-fold> */

#include <vsgXchange/gltf.h>

#include <vsg/animation/AnimationGroup.h>
#include <vsg/animation/Joint.h>
#include <vsg/animation/JointSampler.h>
#include <vsg/animation/TransformSampler.h>
#include <vsg/lighting/DirectionalLight.h>
#include <vsg/lighting/PointLight.h>
#include <vsg/lighting/SpotLight.h>
#include <vsg/maths/transform.h>
#include <vsg/meshshaders/DrawMeshTasks.h>
#include <vsg/nodes/CullGroup.h>
#include <vsg/nodes/CullNode.h>
#include <vsg/nodes/DepthSorted.h>
#include <vsg/nodes/Group.h>
#include <vsg/nodes/InstanceDraw.h>
#include <vsg/nodes/InstanceDrawIndexed.h>
#include <vsg/nodes/Layer.h>
#include <vsg/nodes/MatrixTransform.h>
#include <vsg/nodes/StateGroup.h>
#include <vsg/nodes/Switch.h>
#include <vsg/nodes/VertexDraw.h>
#include <vsg/nodes/VertexIndexDraw.h>
#include <vsg/state/material.h>
#include <vsg/utils/ComputeBounds.h>
#include <vsg/utils/GraphicsPipelineConfigurator.h>

#include <vsg/io/write.h>

#ifdef vsgXchange_draco
#    include <draco/compression/decode.h>
#    include <draco/core/decoder_buffer.h>
#endif

#ifdef vsgXchange_meshoptimizer
#    include <meshoptimizer.h>
#endif

using namespace vsgXchange;

gltf::Builder::Builder()
{
    attributeLookup = {
        {"POSITION", "vsg_Vertex"},
        {"NORMAL", "vsg_Normal"},
        {"TEXCOORD_0", "vsg_TexCoord0"},
        {"TEXCOORD_1", "vsg_TexCoord1"},
        {"TEXCOORD_2", "vsg_TexCoord2"},
        {"TEXCOORD_3", "vsg_TexCoord3"},
        {"COLOR", "vsg_Color"},
        {"COLOR_0", "vsg_Color"},
        {"JOINTS_0", "vsg_JointIndices"},
        {"WEIGHTS_0", "vsg_JointWeights"},
        {"TRANSLATION", "vsg_Translation"},
        {"ROTATION", "vsg_Rotation"},
        {"SCALE", "vsg_Scale"}};
}

void gltf::Builder::assign_extras(ExtensionsExtras& src, vsg::Object& dest)
{
    if (src.extras)
    {
        if (src.extras->object)
        {
            dest.setObject("extras", src.extras->object);
        }
        else if (src.extras->objects)
        {
            dest.setObject("extras", src.extras->objects);
        }
    }
};

void gltf::Builder::assign_name_extras(NameExtensionsExtras& src, vsg::Object& dest)
{
    if (!src.name.empty())
    {
        if (auto joint = dest.cast<vsg::Joint>())
            joint->name = src.name;
        else if (auto animation = dest.cast<vsg::Animation>())
            animation->name = src.name;
        else if (auto animationSampler = dest.cast<vsg::AnimationSampler>())
            animationSampler->name = src.name;
        else
            dest.setValue("name", src.name);
    }

    if (src.extras)
    {
        if (src.extras->object)
        {
            vsg::info("Assignig extras object ", src.extras->object);
            dest.setObject("extras", src.extras->object);
        }
        else if (src.extras->objects)
        {
            vsg::info("Assignig extras objects ", src.extras->object);
            dest.setObject("extras", src.extras->objects);
        }
    }
};

vsg::ref_ptr<vsg::Data> gltf::Builder::createBuffer(vsg::ref_ptr<gltf::Buffer> gltf_buffer)
{
    return gltf_buffer->data;
}

vsg::ref_ptr<vsg::Data> gltf::Builder::createBufferView(vsg::ref_ptr<gltf::BufferView> gltf_bufferView)
{
    if (!gltf_bufferView->buffer)
    {
        vsg::info("Warning: no buffer available to create BufferView.");
        return {};
    }

    if (!vsg_buffers[gltf_bufferView->buffer.value])
    {
        vsg::info("Warning: no vsg::Data available to create BufferView.");
        return {};
    }

    // TODO: decide whether we need to do anything with the BufferView.target
    auto vsg_buffer = vsg::ubyteArray::create(vsg_buffers[gltf_bufferView->buffer.value],
                                              gltf_bufferView->byteOffset,
                                              gltf_bufferView->byteStride,
                                              gltf_bufferView->byteLength / gltf_bufferView->byteStride);
    return vsg_buffer;
}

vsg::ref_ptr<vsg::Data> gltf::Builder::createArray(const std::string& type, uint32_t componentType, glTFid bufferView, uint32_t offset, uint32_t count)
{
    vsg::ref_ptr<vsg::Data> vsg_data;

    auto vsg_bufferView = vsg_bufferViews[bufferView.value];

    auto stride = [&](uint32_t s) -> uint32_t {
        return std::max(vsg_bufferView->properties.stride, s);
    };

    switch (componentType)
    {
    case (COMPONENT_TYPE_BYTE):
        if (type == "SCALAR")
            vsg_data = vsg::byteArray::create(vsg_bufferView, offset, stride(1), count);
        else if (type == "VEC2")
            vsg_data = vsg::bvec2Array::create(vsg_bufferView, offset, stride(2), count);
        else if (type == "VEC3")
            vsg_data = vsg::bvec3Array::create(vsg_bufferView, offset, stride(3), count);
        else if (type == "VEC4")
            vsg_data = vsg::bvec4Array::create(vsg_bufferView, offset, stride(4), count);
        else
            vsg::warn("Unsupported componentType = ", componentType);
        break;
    case (COMPONENT_TYPE_UNSIGNED_BYTE):
        if (type == "SCALAR")
            vsg_data = vsg::ubyteArray::create(vsg_bufferView, offset, stride(1), count);
        else if (type == "VEC2")
            vsg_data = vsg::ubvec2Array::create(vsg_bufferView, offset, stride(2), count);
        else if (type == "VEC3")
            vsg_data = vsg::ubvec3Array::create(vsg_bufferView, offset, stride(3), count);
        else if (type == "VEC4")
            vsg_data = vsg::ubvec4Array::create(vsg_bufferView, offset, stride(4), count);
        else
            vsg::warn("Unsupported componentType = ", componentType);
        break;
    case (COMPONENT_TYPE_SHORT):
        if (type == "SCALAR")
            vsg_data = vsg::shortArray::create(vsg_bufferView, offset, stride(2), count);
        else if (type == "VEC2")
            vsg_data = vsg::svec2Array::create(vsg_bufferView, offset, stride(4), count);
        else if (type == "VEC3")
            vsg_data = vsg::svec3Array::create(vsg_bufferView, offset, stride(6), count);
        else if (type == "VEC4")
            vsg_data = vsg::svec4Array::create(vsg_bufferView, offset, stride(8), count);
        else
            vsg::warn("Unsupported componentType = ", componentType);
        break;
    case (COMPONENT_TYPE_UNSIGNED_SHORT):
        if (type == "SCALAR")
            vsg_data = vsg::ushortArray::create(vsg_bufferView, offset, stride(2), count);
        else if (type == "VEC2")
            vsg_data = vsg::usvec2Array::create(vsg_bufferView, offset, stride(4), count);
        else if (type == "VEC3")
            vsg_data = vsg::usvec3Array::create(vsg_bufferView, offset, stride(6), count);
        else if (type == "VEC4")
            vsg_data = vsg::usvec4Array::create(vsg_bufferView, offset, stride(8), count);
        else
            vsg::warn("Unsupported componentType = ", componentType);
        break;
    case (COMPONENT_TYPE_INT):
        if (type == "SCALAR")
            vsg_data = vsg::intArray::create(vsg_bufferView, offset, stride(4), count);
        else if (type == "VEC2")
            vsg_data = vsg::ivec2Array::create(vsg_bufferView, offset, stride(8), count);
        else if (type == "VEC3")
            vsg_data = vsg::ivec3Array::create(vsg_bufferView, offset, stride(12), count);
        else if (type == "VEC4")
            vsg_data = vsg::ivec4Array::create(vsg_bufferView, offset, stride(16), count);
        else
            vsg::warn("Unsupported componentType = ", componentType);
        break;
    case (COMPONENT_TYPE_UNSIGNED_INT):
        if (type == "SCALAR")
            vsg_data = vsg::uintArray::create(vsg_bufferView, offset, stride(4), count);
        else if (type == "VEC2")
            vsg_data = vsg::uivec2Array::create(vsg_bufferView, offset, stride(8), count);
        else if (type == "VEC3")
            vsg_data = vsg::uivec3Array::create(vsg_bufferView, offset, stride(12), count);
        else if (type == "VEC4")
            vsg_data = vsg::uivec4Array::create(vsg_bufferView, offset, stride(16), count);
        else
            vsg::warn("Unsupported componentType = ", componentType);
        break;
    case (COMPONENT_TYPE_FLOAT):
        if (type == "SCALAR")
            vsg_data = vsg::floatArray::create(vsg_bufferView, offset, stride(4), count);
        else if (type == "VEC2")
            vsg_data = vsg::vec2Array::create(vsg_bufferView, offset, stride(8), count);
        else if (type == "VEC3")
            vsg_data = vsg::vec3Array::create(vsg_bufferView, offset, stride(12), count);
        else if (type == "VEC4")
            vsg_data = vsg::vec4Array::create(vsg_bufferView, offset, stride(16), count);
        //else if (type=="MAT2")   vsg_data = vsg::mat2Array::create(vsg_bufferView, offset, stride(16), count);
        //else if (type=="MAT3")   vsg_data = vsg::mat3Array::create(vsg_bufferView, offset, stride(36), count);
        else if (type == "MAT4")
            vsg_data = vsg::mat4Array::create(vsg_bufferView, offset, stride(64), count);
        else
            vsg::warn("Unsupported componentType = ", componentType);
        break;
    case (COMPONENT_TYPE_DOUBLE):
        if (type == "SCALAR")
            vsg_data = vsg::doubleArray::create(vsg_bufferView, offset, stride(8), count);
        else if (type == "VEC2")
            vsg_data = vsg::dvec2Array::create(vsg_bufferView, offset, stride(16), count);
        else if (type == "VEC3")
            vsg_data = vsg::dvec3Array::create(vsg_bufferView, offset, stride(24), count);
        else if (type == "VEC4")
            vsg_data = vsg::dvec4Array::create(vsg_bufferView, offset, stride(32), count);
        //else if (type=="MAT2")   vsg_data = vsg::dmat2Array::create(vsg_bufferView, offset, stride(32), count);
        //else if (type=="MAT3")   vsg_data = vsg::dmat3Array::create(vsg_bufferView, offset, stride(72), count);
        else if (type == "MAT4")
            vsg_data = vsg::dmat4Array::create(vsg_bufferView, offset, stride(128), count);
        else
            vsg::warn("Unsupported componentType = ", componentType);
        break;
    }

    if (cloneAccessors)
    {
        vsg::info("clonning vsg_data ", vsg_data);
        vsg_data = vsg::clone(vsg_data);
        vsg::info("clonned vsg_data ", vsg_data);
    }

    return vsg_data;
}

vsg::ref_ptr<vsg::Data> gltf::Builder::createAccessor(vsg::ref_ptr<gltf::Accessor> gltf_accessor)
{
    if (!gltf_accessor->bufferView)
    {
        vsg::info("Warning: no bufferView available to create Accessor.");
        return {};
    }

    if (!vsg_bufferViews[gltf_accessor->bufferView.value])
    {
        vsg::info("Warning: no vsg::Data available to create BufferView.");
        return {};
    }

    auto vsg_data = createArray(gltf_accessor->type, gltf_accessor->componentType, gltf_accessor->bufferView, gltf_accessor->byteOffset, gltf_accessor->count);

    if (gltf_accessor->sparse)
    {
        auto sparse = gltf_accessor->sparse;
        auto vsg_indices = createArray("SCALAR", sparse->indices->componentType, sparse->indices->bufferView, sparse->indices->byteOffset, sparse->count);
        auto vsg_values = createArray(gltf_accessor->type, gltf_accessor->componentType, sparse->values->bufferView, sparse->values->byteOffset, sparse->count);

        if (auto uint_indices = vsg_indices.cast<vsg::uintArray>())
        {
            for (size_t i = 0; i < uint_indices->size(); ++i)
            {
                std::memcpy(vsg_data->dataPointer(uint_indices->at(i)), vsg_values->dataPointer(i), vsg_data->valueSize());
            }
        }
        else if (auto ushort_indices = vsg_indices.cast<vsg::ushortArray>())
        {
            for (size_t i = 0; i < ushort_indices->size(); ++i)
            {
                std::memcpy(vsg_data->dataPointer(ushort_indices->at(i)), vsg_values->dataPointer(i), vsg_data->valueSize());
            }
        }
        else
        {
            vsg::warn("gltf::Builder::createAccessor(...) sparse indices type (", sparse->indices->componentType, " not supported. ");
        }
    }

    return vsg_data;
}

vsg::ref_ptr<vsg::Camera> gltf::Builder::createCamera(vsg::ref_ptr<gltf::Camera> gltf_camera)
{
    auto vsg_camera = vsg::Camera::create();

    if (gltf_camera->perspective)
    {
        auto perspective = gltf_camera->perspective;
        // note, vsg::Perspective implements GLU Perspective style settings so uses degress for fov, while glTF uses radians so need to convert to degrees
        vsg_camera->projectionMatrix = vsg::Perspective::create(vsg::degrees(perspective->yfov), perspective->aspectRatio, perspective->znear, perspective->zfar);
    }

    if (gltf_camera->orthographic)
    {
        auto orthographic = gltf_camera->orthographic;
        double halfWidth = orthographic->xmag;  // TODO: figure how to map to GLU/VSG style orthographic
        double halfHeight = orthographic->ymag; // TODO: figure how to mapto GLU/VSG style orthographic
        vsg_camera->projectionMatrix = vsg::Orthographic::create(-halfWidth, halfWidth, -halfHeight, halfHeight, orthographic->znear, orthographic->zfar);
    }

    vsg_camera->name = gltf_camera->name;
    assign_extras(*gltf_camera, *vsg_camera);

    return vsg_camera;
}

vsg::ref_ptr<vsg::Data> gltf::Builder::createImage(vsg::ref_ptr<gltf::Image> gltf_image)
{
    if (gltf_image->data)
    {
        // vsg::info("createImage(", gltf_image, ") gltf_image->data = ", gltf_image->data);
        return gltf_image->data;
    }
    else if (gltf_image->bufferView)
    {
        auto data = vsg_bufferViews[gltf_image->bufferView.value];
        // vsg::info("createImage(", gltf_image, ") bufferView = ", gltf_image->bufferView, ", vsg_bufferView = ", data);
        return data;
    }
    else
    {
        vsg::info("createImage(", gltf_image, ") uri = ", gltf_image->uri, ", nothing to create vsg::Data image from.");
        return {};
    }
}

vsg::ref_ptr<vsg::Sampler> gltf::Builder::createSampler(vsg::ref_ptr<gltf::Sampler> gltf_sampler)
{
    auto vsg_sampler = vsg::Sampler::create();

    vsg_sampler->maxAnisotropy = maxAnisotropy;
    vsg_sampler->anisotropyEnable = (maxAnisotropy > 0.0f) ? VK_TRUE : VK_FALSE;

    // assume mipmapping.
    vsg_sampler->minLod = 0.0f;
    vsg_sampler->maxLod = 16.0f;

    // See https://docs.vulkan.org/spec/latest/chapters/samplers.html for suggestions on mapping from OpenGL style to Vulkan
    switch (gltf_sampler->minFilter)
    {
    case (9728): // NEAREST
        vsg_sampler->minFilter = VK_FILTER_NEAREST;
        vsg_sampler->mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        vsg_sampler->minLod = 0.0f;
        vsg_sampler->maxLod = 0.25f;
        break;
    case (9729): // LINEAR
        vsg_sampler->minFilter = VK_FILTER_LINEAR;
        vsg_sampler->mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        vsg_sampler->minLod = 0.0f;
        vsg_sampler->maxLod = 0.25f;
        break;
    case (9984): // NEAREST_MIPMAP_NEAREST
        vsg_sampler->minFilter = VK_FILTER_NEAREST;
        vsg_sampler->mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        break;
    case (9985): // LINEAR_MIPMAP_NEAREST
        vsg_sampler->minFilter = VK_FILTER_LINEAR;
        vsg_sampler->mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        break;
    case (9986): // NEAREST_MIPMAP_LINEAR
        vsg_sampler->minFilter = VK_FILTER_NEAREST;
        vsg_sampler->mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        break;
    case (9987): // LINEAR_MIPMAP_LINEAR
        vsg_sampler->minFilter = VK_FILTER_LINEAR;
        vsg_sampler->mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        break;
    default:
        vsg::debug("gltf_sampler->minFilter value of ", gltf_sampler->minFilter, " not set, using linear mipmap linear.");
        vsg_sampler->minFilter = VK_FILTER_LINEAR;
        vsg_sampler->mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        break;
    }

    switch (gltf_sampler->magFilter)
    {
    case (9728):
        vsg_sampler->magFilter = VK_FILTER_NEAREST;
        break;
    case (9729):
        vsg_sampler->magFilter = VK_FILTER_LINEAR;
        break;
    default:
        vsg::debug("gltf_sampler->magFilter value of ", gltf_sampler->magFilter, " not set, using default of linear.");
        vsg_sampler->magFilter = VK_FILTER_LINEAR;
        break;
    }

    auto addressMode = [](uint32_t wrap) -> VkSamplerAddressMode {
        switch (wrap)
        {
        case (33071): // CLAMP_TO_EDGE
            return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        case (33648): // MIRRORED_REPEAT
            return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
        case (10497): // REPEAT
            return VK_SAMPLER_ADDRESS_MODE_REPEAT;
        default:
            vsg::warn("gltf_sampler->wrap* value of ", wrap, " not supported.");
            break;
        }
        return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    };

    vsg_sampler->addressModeU = addressMode(gltf_sampler->wrapS);
    vsg_sampler->addressModeV = addressMode(gltf_sampler->wrapT);

    if (sharedObjects)
    {
        sharedObjects->share(vsg_sampler);
    }

    // vsg::info("created sampler { ", vsg_sampler->minFilter, ", ", vsg_sampler->magFilter, ", ", vsg_sampler->mipmapMode, ", ",  gltf_sampler->wrapS, ", ", gltf_sampler->wrapT, "}");

    return vsg_sampler;
}

gltf::Builder::SamplerImage gltf::Builder::createTexture(vsg::ref_ptr<gltf::Texture> gltf_texture)
{
    SamplerImage samplerImage;

    if (gltf_texture->sampler)
    {
        samplerImage.sampler = vsg_samplers[gltf_texture->sampler.value];
    }

    if (gltf_texture->source)
    {
        samplerImage.image = vsg_images[gltf_texture->source.value];
    }

    return samplerImage;
}

vsg::ref_ptr<vsg::DescriptorConfigurator> gltf::Builder::createPbrMaterial(vsg::ref_ptr<gltf::Material> gltf_material)
{
    auto vsg_material = vsg::DescriptorConfigurator::create();

    vsg_material->shaderSet = getOrCreatePbrShaderSet();

    vsg_material->two_sided = gltf_material->doubleSided;
    if (vsg_material->two_sided) vsg_material->defines.insert("VSG_TWO_SIDED_LIGHTING");

    auto pbrMaterialValue = vsg::PbrMaterialValue::create();
    auto& pbrMaterial = pbrMaterialValue->value();

    auto texCoordIndicesValue = vsg::TexCoordIndicesValue::create();
    auto& texCoordIndices = texCoordIndicesValue->value();

    if (gltf_material->pbrMetallicRoughness.baseColorFactor.values.size() == 4)
    {
        auto& baseColorFactor = gltf_material->pbrMetallicRoughness.baseColorFactor.values;
        pbrMaterial.baseColorFactor.set(baseColorFactor[0], baseColorFactor[1], baseColorFactor[2], baseColorFactor[3]);
        // vsg::info("Assigned baseColorFacator ", pbrMaterial.baseColorFactor);
    }

    if (gltf_material->pbrMetallicRoughness.baseColorTexture.index)
    {
        auto& textureInfo = gltf_material->pbrMetallicRoughness.baseColorTexture;
        auto& texture = vsg_textures[textureInfo.index.value];
        if (texture.image)
        {
            // vsg::info("Assigned diffuseMap ", texture.image, ", ", texture.sampler);
            vsg_material->assignTexture("diffuseMap", texture.image, texture.sampler);
            texCoordIndices.diffuseMap = textureInfo.texCoord;

            if (auto texture_transform = textureInfo.extension<KHR_texture_transform>("KHR_texture_transform"))
            {
                vsg_material->setObject("KHR_texture_transform", texture_transform);
            }
        }
        else
        {
            vsg::warn("Could not assign diffuseMap ", textureInfo.index);
        }
    }

    pbrMaterial.metallicFactor = gltf_material->pbrMetallicRoughness.metallicFactor;
    pbrMaterial.roughnessFactor = gltf_material->pbrMetallicRoughness.roughnessFactor;

    if (gltf_material->pbrMetallicRoughness.metallicRoughnessTexture.index)
    {
        auto& textureInfo = gltf_material->pbrMetallicRoughness.metallicRoughnessTexture;
        auto& texture = vsg_textures[textureInfo.index.value];
        if (texture.image)
        {
            // vsg::info("Assigned metallicRoughnessTexture ", texture.image, ", ", texture.sampler);
            vsg_material->assignTexture("mrMap", texture.image, texture.sampler);
            texCoordIndices.mrMap = textureInfo.texCoord;
        }
        else
        {
            vsg::warn("Could not assign metallicRoughnessTexture ", textureInfo.index);
        }
    }

    // TODO : pbrMaterial.diffuseFactor? No glTF mapping?

    if (gltf_material->normalTexture.index)
    {
        // TODO: gltf_material->normalTexture.scale

        auto& textureInfo = gltf_material->normalTexture;
        auto& texture = vsg_textures[textureInfo.index.value];
        if (texture.image)
        {
            // vsg::info("Assigned normalTexture ", texture.image, ", ", texture.sampler, ", scale = ", gltf_material->normalTexture.scale);
            vsg_material->assignTexture("normalMap", texture.image, texture.sampler);
            texCoordIndices.normalMap = textureInfo.texCoord;
        }
        else
        {
            vsg::warn("Could not assign normalTexture ", textureInfo.index);
        }
    }

    if (gltf_material->occlusionTexture.index)
    {
        // TODO: gltf_material->occlusionTexture.strength

        auto& textureInfo = gltf_material->occlusionTexture;
        auto& texture = vsg_textures[textureInfo.index.value];
        if (texture.image)
        {
            // vsg::info("Assigned occlusionTexture ", texture.image, ", ", texture.sampler, ", strength = ", textureInfo.strength);
            vsg_material->assignTexture("aoMap", texture.image, texture.sampler);
            texCoordIndices.aoMap = textureInfo.texCoord;
        }
        else
        {
            vsg::warn("Could not assign occlusionTexture ", textureInfo.index);
        }
    }

    if (gltf_material->emissiveTexture.index)
    {
        auto& textureInfo = gltf_material->emissiveTexture;
        auto& texture = vsg_textures[textureInfo.index.value];
        if (texture.image)
        {
            // vsg::info("Assigned emissiveTexture ", texture.image, ", ", texture.sampler);
            vsg_material->assignTexture("emissiveMap", texture.image, texture.sampler);
            texCoordIndices.emissiveMap = textureInfo.texCoord;
        }
        else
        {
            vsg::warn("Could not assign emissiveTexture ", textureInfo.index);
        }
    }

    if (gltf_material->emissiveFactor.values.size() >= 3)
    {
        pbrMaterial.emissiveFactor.set(gltf_material->emissiveFactor.values[0], gltf_material->emissiveFactor.values[1], gltf_material->emissiveFactor.values[2], 1.0);
        // vsg::info("Set pbrMaterial.emissiveFactor = ", pbrMaterial.emissiveFactor);
    }

    if (gltf_material->alphaMode == "BLEND")
    {
        vsg_material->blending = true;
    }
    else if (gltf_material->alphaMode == "MASK")
    {
        // vsg_material->blending = true; // TODO, do we need to enable blending?
        vsg_material->defines.insert("VSG_ALPHA_TEST");
        pbrMaterial.alphaMaskCutoff = gltf_material->alphaCutoff;
    }

    if (auto materials_specular = gltf_material->extension<KHR_materials_specular>("KHR_materials_specular"))
    {
        float sf = materials_specular->specularFactor;
        pbrMaterial.specularFactor.set(sf, sf, sf, 1.0);

        if (materials_specular->specularTexture.index)
        {
            auto& texture = vsg_textures[materials_specular->specularTexture.index.value];
            if (texture.image)
            {
                // vsg::info("Assigned specularTexture ", texture.image, ", ", texture.sampler);
                vsg_material->assignTexture("specularMap", texture.image, texture.sampler);
            }
            else
            {
                vsg::warn("Could not assign specularTexture ", materials_specular->specularTexture.index);
            }
        }

        if (materials_specular->specularColorFactor.values.size() >= 3)
        {
            auto& specularColorFactor = materials_specular->specularColorFactor.values;
            pbrMaterial.specularFactor.set(specularColorFactor[0], specularColorFactor[1], specularColorFactor[2], 1.0); // TODO, alpha value? Shoult it be specularFactor?
            // vsg::info("Assigned specularColorFactor pbrMaterial.specularFactor ", pbrMaterial.specularFactor);
        }

        if (materials_specular->specularColorTexture.index)
        {
            vsg::info("Not assigned yet: specularColorTexture = ", materials_specular->specularColorTexture.index, ", ", materials_specular->specularColorTexture.texCoord);
        }
    }

    if (auto materials_pbrSpecularGlossiness = gltf_material->extension<KHR_materials_pbrSpecularGlossiness>("KHR_materials_pbrSpecularGlossiness"))
    {

        if (materials_pbrSpecularGlossiness->diffuseFactor.values.size() >= 3)
        {
            auto& diffuseFactor = materials_pbrSpecularGlossiness->diffuseFactor.values;
            pbrMaterial.diffuseFactor.set(diffuseFactor[0], diffuseFactor[1], diffuseFactor[2], 1.0);
        }

        if (materials_pbrSpecularGlossiness->specularFactor.values.size() >= 3)
        {
            auto& specularFactor = materials_pbrSpecularGlossiness->specularFactor.values;
            pbrMaterial.specularFactor.set(specularFactor[0], specularFactor[1], specularFactor[2], 1.0);
        }

        if (materials_pbrSpecularGlossiness->diffuseTexture.index)
        {
            auto& texture = vsg_textures[materials_pbrSpecularGlossiness->diffuseTexture.index.value];
            if (texture.image)
            {
                vsg_material->assignTexture("diffuseMap", texture.image, texture.sampler);
            }
            else
            {
                vsg::warn("Could not assign diffuseTexture ", materials_pbrSpecularGlossiness->diffuseTexture.index);
            }
        }

        if (materials_pbrSpecularGlossiness->specularGlossinessTexture.index)
        {
            auto& texture = vsg_textures[materials_pbrSpecularGlossiness->specularGlossinessTexture.index.value];
            if (texture.image)
            {
                vsg_material->assignTexture("specularMap", texture.image, texture.sampler);
            }
            else
            {
                vsg::warn("Could not assign specularTexture ", materials_pbrSpecularGlossiness->specularGlossinessTexture.index);
            }
        }

        pbrMaterial.specularFactor.a = materials_pbrSpecularGlossiness->glossinessFactor;

        vsg_material->defines.insert("VSG_WORKFLOW_SPECGLOSS");
    }

    if (auto materials_emissive_strength = gltf_material->extension<KHR_materials_emissive_strength>("KHR_materials_emissive_strength"))
    {
        pbrMaterial.emissiveFactor.a = materials_emissive_strength->emissiveStrength;
    }

#if 0
    if (auto materials_ior = gltf_material->extension<KHR_materials_ior>("KHR_materials_ior"))
    {
        vsg::info("Have Index Of Refraction: ", materials_ior);
    }

    if (gltf_material->extensions)
    {
        for(auto& [name, schema] : gltf_material->extensions->values)
        {
            vsg::info("extensions ", name, ", ", schema);
        }
    }
#endif

    vsg_material->assignDescriptor("material", pbrMaterialValue);
    vsg_material->assignDescriptor("texCoordIndices", texCoordIndicesValue);

    // TODO: vsg_material->defines.insert("VSG_WORKFLOW_SPECGLOSS");
    // TODO: VSG -> detailMap

    return vsg_material;
}

vsg::ref_ptr<vsg::DescriptorConfigurator> gltf::Builder::createUnlitMaterial(vsg::ref_ptr<gltf::Material> gltf_material)
{
    auto vsg_material = vsg::DescriptorConfigurator::create();

    vsg_material->shaderSet = getOrCreateFlatShaderSet();

    auto phongMaterialValue = vsg::PhongMaterialValue::create();
    auto& phongMaterial = phongMaterialValue->value();

    auto texCoordIndicesValue = vsg::TexCoordIndicesValue::create();
    auto& texCoordIndices = texCoordIndicesValue->value();

    if (gltf_material->pbrMetallicRoughness.baseColorFactor.values.size() == 4)
    {
        auto& baseColorFactor = gltf_material->pbrMetallicRoughness.baseColorFactor.values;
        phongMaterial.diffuse.set(baseColorFactor[0], baseColorFactor[1], baseColorFactor[2], baseColorFactor[3]);
        // vsg::info("Assigned phongMaterial.diffuse ", pbrMaterial.baseColorFactor);
    }

    if (gltf_material->pbrMetallicRoughness.baseColorTexture.index)
    {
        auto& textureInfo = gltf_material->pbrMetallicRoughness.baseColorTexture;
        auto& texture = vsg_textures[textureInfo.index.value];
        if (texture.image)
        {
            // vsg::info("Assigned diffuseMap ", texture.image, ", ", texture.sampler);
            vsg_material->assignTexture("diffuseMap", texture.image, texture.sampler);
            texCoordIndices.diffuseMap = textureInfo.texCoord;

            if (auto texture_transform = textureInfo.extension<KHR_texture_transform>("KHR_texture_transform"))
            {
                vsg_material->setObject("KHR_texture_transform", texture_transform);
            }
        }
        else
        {
            vsg::warn("Could not assign diffuseMap ", gltf_material->pbrMetallicRoughness.baseColorTexture.index);
        }
    }

    if (gltf_material->alphaMode == "BLEND")
    {
        vsg_material->blending = true;
    }
    else if (gltf_material->alphaMode == "MASK")
    {
        // vsg_material->blending = true; // TODO, do we need to enable blending?
        vsg_material->defines.insert("VSG_ALPHA_TEST");
        phongMaterial.alphaMaskCutoff = gltf_material->alphaCutoff;
    }

    vsg_material->assignDescriptor("material", phongMaterialValue);

    return vsg_material;
}

vsg::ref_ptr<vsg::DescriptorConfigurator> gltf::Builder::createMaterial(vsg::ref_ptr<gltf::Material> gltf_material)
{
    auto vsg_material = vsg::DescriptorConfigurator::create();
    if (auto materials_unlit = gltf_material->extension<KHR_materials_unlit>("KHR_materials_unlit"))
        return createUnlitMaterial(gltf_material);
    else
        return createPbrMaterial(gltf_material);
}

vsg::ref_ptr<vsg::Node> gltf::Builder::createMesh(vsg::ref_ptr<gltf::Mesh> gltf_mesh, MeshExtras& meshExtras)
{
    /*
    struct Attributes : public vsg::Inherit<vsg::JSONParser::Schema, Attributes>
    {
        std::map<std::string, glTFid> values;
    };

    struct Primitive : public vsg::Inherit<ExtensionsExtras, Primitive>
    {
        Attributes attributes;
        glTFid indices;
        glTFid material;
        uint32_t mode = 0;
        vsg::ObjectsSchema<Attributes> targets;
    };

    struct Mesh : public vsg::Inherit<NameExtensionsExtras, Mesh>
    {
        vsg::ObjectsSchema<Primitive> primitives;
        vsg::ValuesSchema<double> weights;
    };
*/

#if 0
    vsg::info("mesh = {");
    vsg::info("    primitives = ", gltf_mesh->primitives.values.size());
    vsg::info("    weight = ", gltf_mesh->weights.values.size());
#endif

    std::vector<vsg::ref_ptr<vsg::Node>> nodes;

    for (auto& primitive : gltf_mesh->primitives.values)
    {
        optimizePrimitive(*primitive, meshExtras);

        vsg::ref_ptr<vsg::DescriptorConfigurator> vsg_material;
        if (primitive->material)
        {
            vsg_material = vsg_materials[primitive->material.value];
        }
        else
        {
            vsg::debug("Material for primitive not assigned, primitive = ", primitive, ", primitive->material = ", primitive->material);
            vsg_material = default_material;
        }

        // handle duplication if material can't be shared
        if (meshExtras.jointSampler)
        {
            // animation requires seperate descriptors for jointMatrices
            vsg_material = vsg::clone(vsg_material);

            // the copy shares the descriptor sets and their layouts so replace them before assigning the joint matrices
            for (auto& ds : vsg_material->descriptorSets)
            {
                if (ds) ds = vsg::DescriptorSet::create(vsg::DescriptorSetLayout::create(ds->setLayout->bindings), ds->descriptors);
            }

            vsg_material->assignDescriptor("jointMatrices", meshExtras.jointSampler->jointMatrices);
        }
        else if ((geometryHints & vsg::ShaderSet::MESHLETS) != 0)
        {
            // mesh shaders require mapping of vertex arrays to descriptors so we need to clone the DescriptorConfigurator so avoid accumulating array settings.
            vsg_material = vsg::clone(vsg_material);
        }

        auto config = vsg::GraphicsPipelineConfigurator::create(vsg_material->shaderSet);
        config->descriptorConfigurator = vsg_material;
        if (options) config->assignInheritedState(options->inheritedState);

#if 0
        vsg::info("    primitive = {");
        vsg::info("        attributes = {");
        for(auto& [semantic, id] : primitive->attributes.values)
        {
             vsg::info("            ", semantic, ", ", id);
        }
        vsg::info("        }");
        vsg::info("        indices = ", primitive->indices);
        vsg::info("        material = ", primitive->material);
        vsg::info("        mode = ", primitive->mode);
        vsg::info("        targets = ", primitive->targets.values.size()) ;

        vsg::info("        * topology = ", topologyLookup[primitive->mode]) ;
        if (primitive->mode==2) vsg::info("        * LINE_LOOP needs special handling.");

        vsg::info("    }");
#endif

        vsg::DataList vertexArrays;

        auto assignArray = [&](Attributes& attrib, VkVertexInputRate vertexInputRate, const std::string& attribute_name) -> bool {
            auto array_itr = attrib.values.find(attribute_name);
            if (array_itr == attrib.values.end()) return false;

            auto name_itr = attributeLookup.find(attribute_name);
            if (name_itr == attributeLookup.end()) return false;

            if (array_itr->second.value >= vsg_accessors.size())
            {
                vsg::warn("gltf::Builder::createMesh() error in assignArray( attrib, vertexIndexRate", attribute_name, "), array index out of range.");
                return false;
            }

            vsg::ref_ptr<vsg::Data> array = vsg_accessors[array_itr->second.value];
            if (!array)
            {
                vsg::warn("gltf::Builder::createMesh() error in assignArray( attrib, vertexIndexRate", attribute_name, "), required array null.");
                return false;
            }

            if (attribute_name == "ROTATION")
            {
                if (auto vec4Rotations = array.cast<vsg::vec4Array>())
                {
                    auto quatArray = vsg::quatArray::create(array, 0, 12, vec4Rotations->size());
                    array = quatArray;
                }
            }
            else if (attribute_name == "TEXCOORD_0" || attribute_name == "TEXCOORD_1" || attribute_name == "TEXCOORD_2" || attribute_name == "TEXCOORD_3")
            {
                if (auto texture_transform = vsg_material->getObject<KHR_texture_transform>("KHR_texture_transform"))
                {
                    vsg::vec2 offset(0.0f, 0.0f);
                    vsg::vec2 scale(1.0f, 1.0f);
                    float rotation = texture_transform->rotation;
                    if (texture_transform->offset.values.size() >= 2) offset.set(texture_transform->offset.values[0], texture_transform->offset.values[1]);
                    if (texture_transform->scale.values.size() >= 2) scale.set(texture_transform->scale.values[0], texture_transform->scale.values[1]);

                    if (auto texCoords = array.cast<vsg::vec2Array>())
                    {
                        float sin_rotation = std::sin(rotation);
                        float cos_rotation = std::cos(rotation);
                        auto transformedTexCoords = vsg::vec2Array::create(texCoords->size());
                        auto dest_itr = transformedTexCoords->begin();
                        for (auto& tc : *texCoords)
                        {
                            auto& dest_tc = *(dest_itr++);
                            dest_tc.x = offset.x + (tc.x * scale.x) * cos_rotation + (tc.y * scale.y) * sin_rotation;
                            dest_tc.y = offset.y + (tc.y * scale.y) * cos_rotation - (tc.x * scale.x) * sin_rotation;
                        }
                        array = transformedTexCoords;
                    }
                }
            }
            else if (attribute_name == "JOINTS_0")
            {
                if (auto ushortCoords = array.cast<vsg::usvec4Array>())
                {
                    auto intCoords = vsg::ivec4Array::create(ushortCoords->size());
                    auto dest_itr = intCoords->begin();
                    for (auto& usc : *ushortCoords)
                    {
                        *(dest_itr++) = vsg::ivec4(usc[0], usc[1], usc[2], usc[3]);
                    }

                    array = intCoords;
                }
                else if (auto ubyteCoords = array.cast<vsg::ubvec4Array>())
                {
                    auto intCoords = vsg::ivec4Array::create(ubyteCoords->size());
                    auto dest_itr = intCoords->begin();
                    for (auto& ubc : *ubyteCoords)
                    {
                        *(dest_itr++) = vsg::ivec4(ubc[0], ubc[1], ubc[2], ubc[3]);
                    }

                    array = intCoords;
                }
            }

            config->assignArray(vertexArrays, name_itr->second, vertexInputRate, array);
            return true;
        };

        if (meshExtras.packedData)
        {
            config->assignArray(vertexArrays, "vsg_PackedVertex", VK_VERTEX_INPUT_RATE_VERTEX, meshExtras.packedData);
        }
        else
        {
            if (!assignArray(primitive->attributes, VK_VERTEX_INPUT_RATE_VERTEX, "POSITION"))
            {
                vsg::warn("gltf::Builder::createMesh() error no vertex array assigned.");
                return {};
            }

            if (!assignArray(primitive->attributes, VK_VERTEX_INPUT_RATE_VERTEX, "NORMAL"))
            {
                auto normal = vsg::vec3Value::create(vsg::vec3(0.0f, 0.0f, 1.0f));
                config->assignArray(vertexArrays, "vsg_Normal", VK_VERTEX_INPUT_RATE_INSTANCE, normal);
            }

            if (!assignArray(primitive->attributes, VK_VERTEX_INPUT_RATE_VERTEX, "TEXCOORD_0"))
            {
                auto texcoord = vsg::vec2Value::create(vsg::vec2(0.0f, 0.0f));
                config->assignArray(vertexArrays, "vsg_TexCoord0", VK_VERTEX_INPUT_RATE_INSTANCE, texcoord);
            }
        }

        assignArray(primitive->attributes, VK_VERTEX_INPUT_RATE_VERTEX, "TEXCOORD_1");
        assignArray(primitive->attributes, VK_VERTEX_INPUT_RATE_VERTEX, "TEXCOORD_2");
        assignArray(primitive->attributes, VK_VERTEX_INPUT_RATE_VERTEX, "TEXCOORD_3");

        uint32_t vertexCount = vertexArrays.empty() ? 0 : static_cast<uint32_t>(vertexArrays.front()->valueCount());
        uint32_t instanceCount = 1;
        if (meshExtras.instancedAttributes)
        {
            for (auto& [name, id] : meshExtras.instancedAttributes->values)
            {
                instanceCount = static_cast<uint32_t>(vsg_accessors[id.value]->valueCount());
            }
        }

        if (!assignArray(primitive->attributes, VK_VERTEX_INPUT_RATE_VERTEX, "COLOR_0"))
        {
            if (instanceNodeHint == vsg::Options::INSTANCE_NONE)
            {
                auto defaultColor = vsg::vec4Array::create(instanceCount, vsg::vec4(1.0f, 1.0f, 1.0f, 1.0f));
                config->assignArray(vertexArrays, "vsg_Color", VK_VERTEX_INPUT_RATE_INSTANCE, defaultColor);
            }
            else if ((instanceNodeHint & vsg::Options::INSTANCE_COLORS) == 0)
            {
                auto defaultColor = vsg::vec4Array::create(vertexCount, vsg::vec4(1.0f, 1.0f, 1.0f, 1.0f));
                config->assignArray(vertexArrays, "vsg_Color", VK_VERTEX_INPUT_RATE_VERTEX, defaultColor);
            }
        }

        if (meshExtras.jointSampler)
        {
            assignArray(primitive->attributes, VK_VERTEX_INPUT_RATE_VERTEX, "JOINTS_0");
            assignArray(primitive->attributes, VK_VERTEX_INPUT_RATE_VERTEX, "WEIGHTS_0");
        }

        if (meshExtras.instancedAttributes)
        {
            assignArray(*meshExtras.instancedAttributes, VK_VERTEX_INPUT_RATE_INSTANCE, "TRANSLATION");
            assignArray(*meshExtras.instancedAttributes, VK_VERTEX_INPUT_RATE_INSTANCE, "ROTATION");
            assignArray(*meshExtras.instancedAttributes, VK_VERTEX_INPUT_RATE_INSTANCE, "SCALE");
        }

        vsg::ref_ptr<vsg::Node> draw;

        if (vertexArrays.empty())
        {
            if (meshExtras.meshlets)
            {
                struct Mesh
                {
                    vsg::uivec4 count = vsg::uivec4(0, 0, 0, 0);
                    vsg::vec4 bounds = vsg::vec4(0.0f, 0.0f, 0.0f, 1.0f);
                    vsg::vec4 texcoordExtents = vsg::vec4(0.0f, 0.0f, 1.0f, 1.0f);
                } mesh;

                mesh.count[0] = meshExtras.meshlets->valueCount();

                config->assignDescriptor("meshlets", meshExtras.meshlets);

                if (meshExtras.meshletVertices)
                {
                    mesh.count[1] = meshExtras.meshletVertices->valueCount();
                    config->assignDescriptor("meshlet_Vertices", meshExtras.meshletVertices);
                }

                if (meshExtras.meshletTriangles)
                {
                    mesh.count[2] = meshExtras.meshletTriangles->valueCount();
                    config->assignDescriptor("meshlet_Triangles", meshExtras.meshletTriangles);
                }

                if (meshExtras.meshletBounds)
                {
                    mesh.count[3] = meshExtras.meshletBounds->valueCount();
                    config->assignDescriptor("meshlet_Bounds", meshExtras.meshletBounds);
                }

                vsg::vec3 origin = meshExtras.meshBounds.min;
                vsg::vec3 extents = meshExtras.meshBounds.max - meshExtras.meshBounds.min;
                mesh.bounds = vsg::vec4(origin.x, origin.y, origin.z, std::max({extents.x, extents.y, extents.z}));
                mesh.texcoordExtents = meshExtras.texcoordExtents;

                config->assignDescriptor("mesh", vsg::Value<Mesh>::create(mesh));

                uint32_t meshletsPerTask = 1;

                // implement temporary fix for task shaders being able to process multiple meshlets at one time
                // will need to come up with a mechanism for setting this meshletsPerTask value, potentially at runtime.
                for (auto& shaderStage : config->shaderSet->stages)
                {
                    if ((shaderStage->stage & VK_SHADER_STAGE_TASK_BIT_EXT) != 0)
                    {
                        // TODO: need to query default from ShaderSet's defines or GLSL headers.
                        meshletsPerTask = 32;
                        break;
                    }
                }

                uint32_t meshletTaskCount = (mesh.count[0] + meshletsPerTask - 1) / meshletsPerTask;

                auto drawMeshTask = vsg::DrawMeshTasks::create(meshletTaskCount, instanceCount, 1);

                draw = drawMeshTask;
            }
            else
            {
                auto drawMeshTask = vsg::DrawMeshTasks::create(1, 1, 1);
                draw = drawMeshTask;
            }
        }
        else
        {

            if (!meshExtras.instancedAttributes && instanceNodeHint != vsg::Options::INSTANCE_NONE)
            {
                if ((instanceNodeHint & vsg::Options::INSTANCE_COLORS) != 0) config->enableArray("vsg_Color", VK_VERTEX_INPUT_RATE_INSTANCE, 16, VK_FORMAT_R32G32B32A32_SFLOAT);
                if ((instanceNodeHint & vsg::Options::INSTANCE_TRANSLATIONS) != 0) config->enableArray("vsg_Translation", VK_VERTEX_INPUT_RATE_INSTANCE, 12, VK_FORMAT_R32G32B32_SFLOAT);
                if ((instanceNodeHint & vsg::Options::INSTANCE_ROTATIONS) != 0) config->enableArray("vsg_Rotation", VK_VERTEX_INPUT_RATE_INSTANCE, 16, VK_FORMAT_R32G32B32A32_SFLOAT);
                if ((instanceNodeHint & vsg::Options::INSTANCE_SCALES) != 0) config->enableArray("vsg_Scale", VK_VERTEX_INPUT_RATE_INSTANCE, 12, VK_FORMAT_R32G32B32_SFLOAT);

                if (primitive->indices)
                {
                    auto instanceDrawIndexed = vsg::InstanceDrawIndexed::create();
                    assign_extras(*primitive, *instanceDrawIndexed);
                    instanceDrawIndexed->assignArrays(vertexArrays);

                    auto indices = vsg_accessors[primitive->indices.value];
                    if (!indices)
                    {
                        vsg::warn("gltf::Builder::createMesh() error required indices array null.");
                        return {};
                    }

                    if (auto ubyte_indices = indices.cast<vsg::ubyteArray>())
                    {
                        // need to promote ubyte indices to ushort as Vulkan requires an extension to be enabled for ubyte indices.
                        auto ushort_indices = vsg::ushortArray::create(ubyte_indices->size());
                        auto itr = ushort_indices->begin();
                        for (auto value : *ubyte_indices)
                        {
                            *(itr++) = static_cast<uint16_t>(value);
                        }

                        instanceDrawIndexed->assignIndices(ushort_indices);
                        instanceDrawIndexed->indexCount = static_cast<uint32_t>(ushort_indices->valueCount());
                    }
                    else
                    {
                        instanceDrawIndexed->assignIndices(indices);
                        instanceDrawIndexed->indexCount = static_cast<uint32_t>(indices->valueCount());
                    }
                    draw = instanceDrawIndexed;
                }
                else
                {
                    auto instanceDraw = vsg::InstanceDraw::create();
                    assign_extras(*primitive, *instanceDraw);
                    instanceDraw->assignArrays(vertexArrays);
                    instanceDraw->vertexCount = vertexCount;
                    draw = instanceDraw;
                }
            }
            else if (primitive->indices)
            {
                auto vid = vsg::VertexIndexDraw::create();
                assign_extras(*primitive, *vid);
                vid->assignArrays(vertexArrays);
                vid->instanceCount = instanceCount;

                auto indices = vsg_accessors[primitive->indices.value];
                if (!indices)
                {
                    vsg::warn("gltf::Builder::createMesh() error required indices array null.");
                    return {};
                }

                if (auto ubyte_indices = indices.cast<vsg::ubyteArray>())
                {
                    // need to promote ubyte indices to ushort as Vulkan requires an extension to be enabled for ubyte indices.
                    auto ushort_indices = vsg::ushortArray::create(ubyte_indices->size());
                    auto itr = ushort_indices->begin();
                    for (auto value : *ubyte_indices)
                    {
                        *(itr++) = static_cast<uint16_t>(value);
                    }

                    vid->assignIndices(ushort_indices);
                    vid->indexCount = static_cast<uint32_t>(ushort_indices->valueCount());
                }
                else
                {
                    vid->assignIndices(indices);
                    vid->indexCount = static_cast<uint32_t>(indices->valueCount());
                }

                draw = vid;
            }
            else
            {
                auto vd = vsg::VertexDraw::create();
                assign_extras(*primitive, *vd);
                vd->assignArrays(vertexArrays);
                vd->instanceCount = instanceCount;
                vd->vertexCount = vertexCount;
                draw = vd;
            }
        }

        // set the GraphicsPipelineStates to the required values.
        struct SetPipelineStates : public vsg::Visitor
        {
            VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
            bool blending = false;
            bool two_sided = false;

            SetPipelineStates(VkPrimitiveTopology in_topology, bool in_blending, bool in_two_sided) :
                topology(in_topology), blending(in_blending), two_sided(in_two_sided) {}

            void apply(vsg::Object& object) { object.traverse(*this); }
            void apply(vsg::RasterizationState& rs)
            {
                if (two_sided) rs.cullMode = VK_CULL_MODE_NONE;
            }
            void apply(vsg::InputAssemblyState& ias) { ias.topology = topology; }
            void apply(vsg::ColorBlendState& cbs) { cbs.configureAttachments(blending); }

        } sps(topologyLookup[primitive->mode], vsg_material->blending, vsg_material->two_sided);

        config->accept(sps);

        if (sharedObjects)
            sharedObjects->share(config, [](auto gpc) { gpc->init(); });
        else
            config->init();

        // create StateGroup as the root of the scene/command graph to hold the GraphicsPipeline, and binding of Descriptors to decorate the whole graph
        auto stateGroup = vsg::StateGroup::create();

        config->copyTo(stateGroup, sharedObjects);

        stateGroup->addChild(draw);

        if (vsg_material->blending)
        {
            if (meshExtras.instancedAttributes || instanceNodeHint != vsg::Options::INSTANCE_NONE)
            {
#if 0
                auto layer = vsg::Layer::create();
                layer->binNumber = 10;
                layer->child = stateGroup;

                nodes.push_back(layer);
#else
                nodes.push_back(stateGroup);
#endif
            }
            else
            {
                std::stack<vsg::dmat4> matrices; // to use computeBounds we need to pass in matrix stack.
                auto bounds = computeBound(*gltf_mesh, meshExtras, matrices);
                if (bounds)
                {
                    vsg::dvec3 center = (bounds.min + bounds.max) * 0.5;
                    double radius = vsg::length(bounds.max - bounds.min) * 0.5;

                    auto depthSorted = vsg::DepthSorted::create();
                    depthSorted->binNumber = 10;
                    depthSorted->bound.set(center[0], center[1], center[2], radius);
                    depthSorted->child = stateGroup;

                    nodes.push_back(depthSorted);
                }
                else
                {
                    nodes.push_back(stateGroup);
                }
            }
        }
        else
        {
            nodes.push_back(stateGroup);
        }
    }

    if (nodes.empty())
    {
        vsg::warn("Empty mesh");
        return {};
    }

    vsg::ref_ptr<vsg::Node> vsg_mesh;
    if (nodes.size() == 1)
    {
        // vsg::info("Mesh with single primtiive");
        vsg_mesh = nodes.front();
    }
    else
    {
        // vsg::info("Mesh with multiple primtiives - could possible use vsg::Geomterty.");
        auto group = vsg::Group::create();
        for (auto node : nodes)
        {
            group->addChild(node);
        }

        vsg_mesh = group;
    }

    assign_name_extras(*gltf_mesh, *vsg_mesh);

    return vsg_mesh;
}

bool gltf::Builder::getTransform(gltf::Node& node, vsg::dmat4& matrix)
{
    if (node.matrix.values.size() == 16)
    {
        auto& m = node.matrix.values;
        matrix.set(m[0], m[1], m[2], m[3],
                   m[4], m[5], m[6], m[7],
                   m[8], m[9], m[10], m[11],
                   m[12], m[13], m[14], m[15]);
        return true;
    }
    else if (!(node.translation.values.empty()) ||
             !(node.rotation.values.empty()) ||
             !(node.scale.values.empty()))
    {
        auto& t = node.translation.values;
        auto& r = node.rotation.values;
        auto& s = node.scale.values;

        vsg::dvec3 vsg_t(0.0, 0.0, 0.0);
        vsg::dquat vsg_r;
        vsg::dvec3 vsg_s(1.0, 1.0, 1.0);

        if (t.size() >= 3) vsg_t.set(t[0], t[1], t[2]);
        if (r.size() >= 4) vsg_r.set(r[0], r[1], r[2], r[3]);
        if (s.size() >= 3) vsg_s.set(s[0], s[1], s[2]);

        matrix = vsg::translate(vsg_t) * vsg::rotate(vsg_r) * vsg::scale(vsg_s);
        return true;
    }
    else
    {
        return false;
    }
}

#ifdef vsgXchange_meshoptimizer
void gltf::Builder::optimizePrimitive(gltf::Primitive& primitive, MeshExtras& meshExtras)
{
    if (!optimize_mesh && !build_meshlets && !build_spatial_meshlets) return;

    vsg::debug("optimizePrimitive(", &primitive, ") optimize_mesh= ", optimize_mesh, ", build_meshlets = ", build_meshlets, " supported.");

    VkPrimitiveTopology topology = topologyLookup[primitive.mode];
    if (topology < VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST || VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN > VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN)
    {
        vsg::info("Not a triangle representation, topology = ", topology);
        return;
    }
    else if (topology == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP)
    {
        vsg::info("Need to convert from TRIANGLE_STRIP to TRIANGLE_LIST");
        return;
    }
    else if (topology == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN)
    {
        vsg::info("Need to convert from TRIANGLE_FAN to TRIANGLE_LIST");
        return;
    }

    std::map<std::string, vsg::ref_ptr<vsg::Data>> perVertexArrays;
    auto registerPerVertexArray = [&](vsgXchange::gltf::Attributes& attrib, VkVertexInputRate vertexInputRate, const std::string& attribute_name) -> vsg::ref_ptr<vsg::Data> {
        if (vertexInputRate != VK_VERTEX_INPUT_RATE_VERTEX) return {};

        auto array_itr = attrib.values.find(attribute_name);
        if (array_itr == attrib.values.end()) return {};

        if (array_itr->second.value >= vsg_accessors.size())
        {
            vsg::warn("gltf::Builder::optimizePrimitive() error in registerPerVertexArray( attrib, vertexIndexRate", attribute_name, "), array index out of range.");
            return {};
        }

        return (perVertexArrays[attribute_name] = vsg_accessors[array_itr->second.value]);
    };

    if (auto data = registerPerVertexArray(primitive.attributes, VK_VERTEX_INPUT_RATE_VERTEX, "POSITION"))
    {
        if (data->valueSize() < 12)
        {
            vsg::info("POSITION array incompatible with mesh_optimizer usage. data = ", data);
            return;
        }
    }
    else
    {
        vsg::info("gltf::Builder::optimizePrimitive() : No POSITION array available, incompatible with mesh_optimizer usage.");
        return;
    }

    registerPerVertexArray(primitive.attributes, VK_VERTEX_INPUT_RATE_VERTEX, "NORMAL");
    registerPerVertexArray(primitive.attributes, VK_VERTEX_INPUT_RATE_VERTEX, "TEXCOORD_0");
    registerPerVertexArray(primitive.attributes, VK_VERTEX_INPUT_RATE_VERTEX, "TEXCOORD_1");
    registerPerVertexArray(primitive.attributes, VK_VERTEX_INPUT_RATE_VERTEX, "TEXCOORD_2");
    registerPerVertexArray(primitive.attributes, VK_VERTEX_INPUT_RATE_VERTEX, "TEXCOORD_3");
    registerPerVertexArray(primitive.attributes, VK_VERTEX_INPUT_RATE_VERTEX, "COLOR_0");

    if (meshExtras.jointSampler)
    {
        registerPerVertexArray(primitive.attributes, VK_VERTEX_INPUT_RATE_VERTEX, "JOINTS_0");
        registerPerVertexArray(primitive.attributes, VK_VERTEX_INPUT_RATE_VERTEX, "WEIGHTS_0");
    }

    vsg::box mesh_bounds;
    if (auto itr = perVertexArrays.find("POSITION"); itr != perVertexArrays.end())
    {
        if (auto vertices = itr->second.cast<vsg::vec3Array>())
        {
            for (auto& v : *vertices)
            {
                mesh_bounds.add(v);
            }
        }
    }
    meshExtras.meshBounds = mesh_bounds;

    struct QuantizeArray : public vsg::Visitor
    {
        float q;
        QuantizeArray(float in_q = 1e-5f) : q(in_q) {}

        inline void _quantize(float& v)
        {
            v = std::round(v / q) * q;
            if (v == -0.0f) v = 0.0f;
        }

        inline void quantize(float& v) { _quantize(v); }
        inline void quantize(vsg::vec2& v)
        {
            _quantize(v.x);
            _quantize(v.y);
        }
        inline void quantize(vsg::vec3& v)
        {
            _quantize(v.x);
            _quantize(v.y);
            _quantize(v.z);
        }
        inline void quantize(vsg::vec4& v)
        {
            _quantize(v.x);
            _quantize(v.y);
            _quantize(v.z);
            _quantize(v.w);
        }

        void apply(vsg::floatArray& array) override
        {
            for (auto& v : array) quantize(v);
        }
        void apply(vsg::vec2Array& array) override
        {
            for (auto& v : array) quantize(v);
        }
        void apply(vsg::vec3Array& array) override
        {
            for (auto& v : array) quantize(v);
        }
        void apply(vsg::vec4Array& array) override
        {
            for (auto& v : array) quantize(v);
        }
    } quantizeArray(quantization);

    bool quantizeArrays = quantization != 0.0f;
    uint32_t vertexSize = 0;
    uint32_t vertexCount = 0;
    for (auto& [name, array] : perVertexArrays)
    {
        if (quantizeArrays) array->accept(quantizeArray);
        vertexSize += array->valueSize();
        if (array->valueCount() > vertexCount) vertexCount = array->valueCount();
    }

    std::vector<uint8_t> vertexData(vertexSize * vertexCount, 127);
    uint32_t base = 0;
    unsigned int xPos = 0;
    for (auto& [name, array] : perVertexArrays)
    {
        if (name == "POSITION") xPos = base;
        for (uint32_t i = 0; i < array->valueCount(); ++i)
        {
            std::memcpy(&vertexData[base + i * vertexSize], array->dataPointer(i), array->valueSize());
        }
        base += array->valueSize();
    }

    vsg::ref_ptr<vsg::Data> indices;
    if (primitive.indices)
    {
        indices = vsg_accessors[primitive.indices.value];
    }

    std::vector<unsigned int> original_indices;

    if (indices)
    {
        struct CopyIndices : public vsg::ConstVisitor
        {
            std::vector<unsigned int>& target;
            CopyIndices(std::vector<unsigned int>& in_indices) : target(in_indices) {}
            void apply(const vsg::ubyteArray& src) override
            {
                target.resize(src.valueCount());
                for (unsigned int i = 0; i < target.size(); ++i) target[i] = src[i];
            }
            void apply(const vsg::ushortArray& src) override
            {
                target.resize(src.valueCount());
                for (unsigned int i = 0; i < target.size(); ++i) target[i] = src[i];
            }
            void apply(const vsg::uintArray& src) override
            {
                target.resize(src.valueCount());
                for (unsigned int i = 0; i < target.size(); ++i) target[i] = src[i];
            }
        } copyIndices(original_indices);

        indices->accept(copyIndices);
    }
    else
    {
        vsg::debug("creating indices");
        original_indices.resize(vertexCount);
        for (uint32_t i = 0; i < vertexCount; ++i)
        {
            original_indices[i] = i;
        }
    }

    std::vector<unsigned int> remap(vertexCount);

    size_t totalRemappedVertices = meshopt_generateVertexRemap(&remap[0], &original_indices.front(), original_indices.size(), &vertexData.front(), vertexCount, vertexSize);

    vsg::debug("    after meshopt_generateVertexRemap(...) vertexCount = ", vertexCount, ", totalRemappedVertices = ", totalRemappedVertices);

    std::vector<unsigned int> remapped_indices(original_indices.size());
    meshopt_remapIndexBuffer(&remapped_indices[0], &original_indices.front(), original_indices.size(), &remap[0]);

    std::vector<uint8_t> remapped_vertexData(vertexSize * totalRemappedVertices, 0);
    meshopt_remapVertexBuffer(&remapped_vertexData.front(), &vertexData.front(), vertexCount, vertexSize, &remap[0]);

    meshopt_optimizeVertexCache(&remapped_indices.front(), &remapped_indices.front(), remapped_indices.size(), totalRemappedVertices);

#    if 0
    float threshold = 1.05;
    meshopt_optimizeOverdraw(&remapped_indices.front(), &remapped_indices.front(), remapped_indices.size(), reinterpret_cast<float*>(&remapped_vertexData[xPos]), totalRemappedVertices, vertexSize, threshold);
    vsg::info("after overdraw optimization, remapped_indices = ", remapped_indices);
#    endif

    std::vector<uint8_t> final_vertexData(vertexSize * totalRemappedVertices, 0);
    uint32_t optimized_vertexCount = meshopt_optimizeVertexFetch(&final_vertexData.front(), &remapped_indices.front(), remapped_indices.size(), &remapped_vertexData.front(), vertexCount, vertexSize);

    vsg::debug("after meshopt_optimizeVertexFetch optimization, optimized_vertexCount = ", optimized_vertexCount);

    if (!remapped_indices.empty())
    {
        size_t size_after_filterIndexBuffer = meshopt_filterIndexBuffer(&remapped_indices[0], &remapped_indices[0], remapped_indices.size(), &final_vertexData[xPos], final_vertexData.size(), sizeof(float) * 3, vertexSize);
        if (size_after_filterIndexBuffer != remapped_indices.size())
        {
            vsg::debug("meshopt_filterIndexBuffer() before indices = ", remapped_indices.size(), ", after = ", size_after_filterIndexBuffer);
            remapped_indices.resize(size_after_filterIndexBuffer);
        }
    }

    if (optimized_vertexCount != vertexCount || original_indices.size() != remapped_indices.size())
    {
        vsg::debug("mesh reduction ratio = ", float(optimized_vertexCount) / float(vertexCount));
        vsg::debug("index ratio = ", float(remapped_indices.size()) / float(original_indices.size()), ", indices changed = ", vsg::compare_value_container(original_indices, remapped_indices));
    }
    else
    {
        vsg::debug("mesh no change in vertex count, indices changed = ", vsg::compare_value_container(original_indices, remapped_indices));
    }

    // replace indices
    if (remapped_indices.size() > 65536)
    {
        indices = vsg::uintArray::create(remapped_indices.size());
        std::memcpy(indices->dataPointer(), remapped_indices.data(), remapped_indices.size() * 4);
    }
    else
    {
        auto ushort_indices = vsg::ushortArray::create(remapped_indices.size());
        for (size_t i = 0; i < remapped_indices.size(); ++i)
        {
            ushort_indices->set(i, remapped_indices[i]);
        }
        indices = ushort_indices;
    }

    primitive.indices.value = vsg_accessors.size();
    vsg_accessors.push_back(indices);

    struct CloneArray : public vsg::ConstVisitor
    {
        uint32_t count = 0;
        vsg::ref_ptr<vsg::Data> data;

        bool mapVec3ArrayToVec4Array = false;

        vsg::vec4 initializer = {0.0f, 0.0f, 0.0f, 1.0f};

        CloneArray(uint32_t c) : count(c) {}

        void apply(const vsg::Object& object) override { vsg::info("CloneArray::apply(", object.className(), ") not supported"); }
        void apply(const vsg::floatArray& array) override { data = vsg::floatArray::create(count, vsg::Data::Properties{array.properties.format}); }
        void apply(const vsg::vec2Array& array) override { data = vsg::vec2Array::create(count, vsg::Data::Properties{array.properties.format}); }
        void apply(const vsg::vec3Array& array) override
        {
            if (mapVec3ArrayToVec4Array)
                data = vsg::vec4Array::create(count, initializer, vsg::Data::Properties{VK_FORMAT_R32G32B32A32_SFLOAT});
            else
                data = vsg::vec3Array::create(count, vsg::Data::Properties{array.properties.format});
        }
        void apply(const vsg::bvec3Array& array) override { data = vsg::bvec3Array::create(count, vsg::Data::Properties{array.properties.format}); }
        void apply(const vsg::ubvec3Array& array) override { data = vsg::ubvec3Array::create(count, vsg::Data::Properties{array.properties.format}); }
        void apply(const vsg::svec3Array& array) override { data = vsg::svec3Array::create(count, vsg::Data::Properties{array.properties.format}); }
        void apply(const vsg::usvec3Array& array) override { data = vsg::usvec3Array::create(count, vsg::Data::Properties{array.properties.format}); }
        void apply(const vsg::ivec3Array& array) override { data = vsg::ivec3Array::create(count, vsg::Data::Properties{array.properties.format}); }
        void apply(const vsg::uivec3Array& array) override { data = vsg::uivec3Array::create(count, vsg::Data::Properties{array.properties.format}); }
        void apply(const vsg::vec4Array& array) override { data = vsg::vec4Array::create(count, vsg::Data::Properties{array.properties.format}); }
        void apply(const vsg::bvec4Array& array) override { data = vsg::bvec4Array::create(count, vsg::Data::Properties{array.properties.format}); }
        void apply(const vsg::ubvec4Array& array) override { data = vsg::ubvec4Array::create(count, vsg::Data::Properties{array.properties.format}); }
        void apply(const vsg::svec4Array& array) override { data = vsg::svec4Array::create(count, vsg::Data::Properties{array.properties.format}); }
        void apply(const vsg::usvec4Array& array) override { data = vsg::usvec4Array::create(count, vsg::Data::Properties{array.properties.format}); }
        void apply(const vsg::ivec4Array& array) override { data = vsg::ivec4Array::create(count, vsg::Data::Properties{array.properties.format}); }
        void apply(const vsg::uivec4Array& array) override { data = vsg::uivec4Array::create(count, vsg::Data::Properties{array.properties.format}); }
    } cloneArray(totalRemappedVertices);

    cloneArray.mapVec3ArrayToVec4Array = false;

    if (packed_vertices)
    {
        vsg::vec4& texcoordExtents = meshExtras.texcoordExtents;
        if (auto itr = perVertexArrays.find("TEXCOORD_0"); itr != perVertexArrays.end())
        {
            texcoordExtents.set(std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest());
            if (auto texcoords = itr->second.cast<vsg::vec2Array>())
            {
                for (auto& tc : *texcoords)
                {
                    if (tc.x < texcoordExtents[0]) texcoordExtents[0] = tc.x;
                    if (tc.y < texcoordExtents[1]) texcoordExtents[1] = tc.y;
                    if (tc.x > texcoordExtents[2]) texcoordExtents[2] = tc.x;
                    if (tc.y > texcoordExtents[3]) texcoordExtents[3] = tc.y;
                }
            }
        }
        else
        {
            texcoordExtents.set(0.0f, 0.0f, 0.0f, 0.0f);
        }

        auto packedData = vsg::uint64Array::create(totalRemappedVertices);
        meshExtras.packedData = packedData;

        int vertex_offset = -1;
        int normal_offset = -1;
        int texcoord_offset = -1;

        base = 0;
        for (auto& [name, array] : perVertexArrays)
        {
            if (name == "POSITION")
                vertex_offset = base;
            else if (name == "NORMAL")
                normal_offset = base;
            else if (name == "TEXCOORD_0")
                texcoord_offset = base;

            base += array->valueSize();
        }

        vsg::vec3 origin = mesh_bounds.min;
        vsg::vec3 extents = mesh_bounds.max - mesh_bounds.min;
        float scale = 1.0f / std::max({extents.x, extents.y, extents.z});

        vsg::vec2 texcoordOrigin(texcoordExtents[0], texcoordExtents[1]);
        vsg::vec2 texcoordScale(texcoordExtents[2] - texcoordExtents[0], texcoordExtents[3] - texcoordExtents[1]);
        if (texcoordScale.x != 0.0f) texcoordScale.x = 1.0f / texcoordScale.x;
        if (texcoordScale.y != 0.0f) texcoordScale.y = 1.0f / texcoordScale.y;

        for (uint32_t i = 0; i < totalRemappedVertices; ++i)
        {
            vsg::vec3 v(0.0f, 0.0f, 0.0f);
            vsg::vec3 n(0.0f, 0.0f, 1.0f);
            vsg::vec2 tc(0.0f, 0.0f);
            if (vertex_offset >= 0) v = (*reinterpret_cast<vsg::vec3*>(&final_vertexData[vertex_offset + i * vertexSize]) - origin) * scale;
            if (normal_offset >= 0) n = *reinterpret_cast<vsg::vec3*>(&final_vertexData[normal_offset + i * vertexSize]);
            if (texcoord_offset >= 0) tc = (*reinterpret_cast<vsg::vec2*>(&final_vertexData[texcoord_offset + i * vertexSize]) - texcoordOrigin) * texcoordScale;

            float azim = std::atan2(n.y, n.x);
            float elev = std::acos(n.z);

            if (azim < 0.0f) azim += (2.0f * vsg::PIf);

            azim /= (2.0f * vsg::PIf);
            elev /= vsg::PIf;

            if (v.x < 0.0f) v.x = 0.0f;
            if (v.y < 0.0f) v.y = 0.0f;
            if (v.z < 0.0f) v.z = 0.0f;
            if (v.x > 1.0f) v.x = 1.0f;
            if (v.y > 1.0f) v.y = 1.0f;
            if (v.z > 1.0f) v.z = 1.0f;

            uint64_t packed = static_cast<uint64_t>(v.x * 2047.0f) |
                              static_cast<uint64_t>(v.y * 2047.0f) << 11 |
                              static_cast<uint64_t>(v.z * 2047.0f) << 22 |
                              (static_cast<uint64_t>(azim * 255.0) & 0xFF) << 33 |
                              (static_cast<uint64_t>(elev * 127.0) & 0x7F) << 41 |
                              static_cast<uint64_t>(std::min(tc.x * 255.0f, 255.0f)) << 48 |
                              static_cast<uint64_t>(std::min(tc.y * 255.0f, 255.0f)) << 56;

            packedData->set(i, packed);
        }

        perVertexArrays.erase("POSITION");
        perVertexArrays.erase("NORMAL");
        perVertexArrays.erase("TEXCOORD_0");
    }

    // replace vertices
    base = 0;
    for (auto& [name, array] : perVertexArrays)
    {
        auto copyData = [&totalRemappedVertices](const uint8_t* src, size_t src_stride, uint8_t* dest, size_t dest_stride, size_t dest_copy) -> void {
            for (uint32_t i = 0; i < totalRemappedVertices; ++i)
            {
                std::memcpy(dest, src, dest_copy);
                dest += dest_stride;
                src += src_stride;
            }
        };

        array->accept(cloneArray);
        auto new_array = cloneArray.data;

        if (new_array)
        {
            size_t dest_stride = new_array->properties.stride;
            size_t dest_copy = dest_stride;
            uint8_t* dest = static_cast<uint8_t*>(new_array->dataPointer());

            const uint8_t* src = &final_vertexData[base];
            copyData(src, vertexSize, dest, dest_stride, dest_copy);

            auto array_itr = primitive.attributes.values.find(name);

            array_itr->second.value = vsg_accessors.size();
            vsg_accessors.push_back(new_array);
        }

        base += array->valueSize();
    }

    if (meshExtras.packedData)
    {
        vsg::write(meshExtras.packedData, "packedData.vsgt");
    }

    if (build_meshlets || build_spatial_meshlets)
    {
        size_t max_meshlets = 0;
        size_t meshlet_count = 0;

        std::vector<meshopt_Meshlet> meshlets;
        std::vector<unsigned int> meshlet_vertices(remapped_indices.size());
        std::vector<unsigned char> meshlet_triangles(remapped_indices.size());

        if (build_spatial_meshlets)
        {
            max_meshlets = meshopt_buildMeshletsBound(remapped_indices.size(), meshlet_max_vertices, meshlet_min_triangles);
            meshlets.resize(max_meshlets);

            meshlet_count = meshopt_buildMeshletsSpatial(meshlets.data(), meshlet_vertices.data(), meshlet_triangles.data(), remapped_indices.data(),
                                                         remapped_indices.size(), reinterpret_cast<float*>(&final_vertexData[xPos]), final_vertexData.size(), vertexSize, meshlet_max_vertices, meshlet_min_triangles, meshlet_max_triangles, meshlet_fill_weight);
        }
        else
        {
            max_meshlets = meshopt_buildMeshletsBound(remapped_indices.size(), meshlet_max_vertices, meshlet_max_triangles);
            meshlets.resize(max_meshlets);

            meshlet_count = meshopt_buildMeshlets(meshlets.data(), meshlet_vertices.data(), meshlet_triangles.data(), remapped_indices.data(),
                                                  remapped_indices.size(), reinterpret_cast<float*>(&final_vertexData[xPos]), final_vertexData.size(), vertexSize, meshlet_max_vertices, meshlet_max_triangles, meshlet_cone_weight);
        }

        if (meshlet_count > 0)
        {
            const meshopt_Meshlet& last = meshlets[meshlet_count - 1];

            meshlet_vertices.resize(last.vertex_offset + last.vertex_count);
            meshlet_triangles.resize(last.triangle_offset + last.triangle_count * 3);
            meshlets.resize(meshlet_count);

            meshExtras.meshletBounds = vsg::vec4Array::create(meshlet_count);
            size_t i = 0;

            for (auto& meshlet : meshlets)
            {
                meshopt_optimizeMeshlet(&meshlet_vertices[meshlet.vertex_offset], &meshlet_triangles[meshlet.triangle_offset], meshlet.triangle_count, meshlet.vertex_count);

                meshopt_Bounds bounds = meshopt_computeMeshletBounds(&meshlet_vertices[meshlet.vertex_offset], &meshlet_triangles[meshlet.triangle_offset], meshlet.triangle_count, reinterpret_cast<float*>(&final_vertexData[xPos]), final_vertexData.size(), vertexSize);
                meshExtras.meshletBounds->set(i++, vsg::vec4(bounds.center[0], bounds.center[1], bounds.center[2], bounds.radius));
                ;
            }

            meshExtras.meshlets = vsg::uivec4Array::create(meshlets.size());
            std::memcpy(meshExtras.meshlets->dataPointer(), meshlets.data(), meshExtras.meshlets->dataSize());

            meshExtras.meshletVertices = vsg::uintArray::create(meshlet_vertices.size());
            std::memcpy(meshExtras.meshletVertices->dataPointer(), meshlet_vertices.data(), meshExtras.meshletVertices->dataSize());

            meshExtras.meshletTriangles = vsg::ubyteArray::create(meshlet_triangles.size());
            std::memcpy(meshExtras.meshletTriangles->dataPointer(), meshlet_triangles.data(), meshExtras.meshletTriangles->dataSize());
        }
    }
}
#else
void gltf::Builder::optimizePrimitive(gltf::Primitive&, MeshExtras&)
{
    if (!optimize_mesh && !build_meshlets && !build_spatial_meshlets) return;

    vsg::warn("gltf::Builder::optimizePrimitive(..) not supported, requires meshoptimizer dependency.");
}
#endif

vsg::ref_ptr<vsg::Light> gltf::Builder::createLight(vsg::ref_ptr<gltf::Light> gltf_light)
{
    bool range_set = gltf_light->range != std::numeric_limits<float>::max();

    vsg::ref_ptr<vsg::Light> vsg_light;
    if (gltf_light->type == "directional")
    {
        auto directionalLight = vsg::DirectionalLight::create();
        vsg_light = directionalLight;
    }
    else if (gltf_light->type == "point")
    {
        auto pointLight = vsg::PointLight::create();
        if (range_set) pointLight->radius = gltf_light->range;
        vsg_light = pointLight;
    }
    else if (gltf_light->type == "spot")
    {
        auto spotLight = vsg::SpotLight::create();
        if (range_set) spotLight->radius = gltf_light->range;
        vsg_light = spotLight;
        if (gltf_light->spot)
        {
            spotLight->innerAngle = gltf_light->spot->innerConeAngle;
            spotLight->outerAngle = gltf_light->spot->outerConeAngle;
        }
    }
    else
    {
        return {};
    }

    vsg_light->name = gltf_light->name;
    vsg_light->intensity = gltf_light->intensity;
    if (gltf_light->color.values.size() >= 3) vsg_light->color.set(gltf_light->color.values[0], gltf_light->color.values[1], gltf_light->color.values[2]);

    return vsg_light;
}

vsg::ref_ptr<vsg::Animation> gltf::Builder::createAnimation(vsg::ref_ptr<gltf::Animation> gltf_animation)
{
    vsg::LogOutput log;

    auto vsg_animation = vsg::Animation::create();
    vsg_animation->name = gltf_animation->name;

    // gltf_animation->report(log);

    struct NodeChannels
    {
        vsg::ref_ptr<AnimationChannel> translation;
        vsg::ref_ptr<AnimationChannel> rotation;
        vsg::ref_ptr<AnimationChannel> scale;
        vsg::ref_ptr<AnimationChannel> weights;
    };

    std::map<uint32_t, NodeChannels> nodeChannels;

    for (auto& channel : gltf_animation->channels.values)
    {
        auto node_id = channel->target.node.value;
        auto node = model->nodes.values[node_id];

        if (channel->target.path == "translation")
            nodeChannels[node_id].translation = channel;
        else if (channel->target.path == "rotation")
            nodeChannels[node_id].rotation = channel;
        else if (channel->target.path == "scale")
            nodeChannels[node_id].scale = channel;
        else if (channel->target.path == "weights")
            nodeChannels[node_id].weights = channel;
        else
            vsg::warn("gltf::Builder::createAnimation() unsupported AnimationChannel.target.path of ", channel->target.path);
    }

    for (auto& [node_id, channels] : nodeChannels)
    {
        auto node = model->nodes.values[node_id];
        if (channels.translation || channels.rotation || channels.scale)
        {
            auto keyframes = vsg::TransformKeyframes::create();
            keyframes->name = node->name;

            if (channels.translation)
            {
                auto samplerID = channels.translation->sampler.value;
                auto sampler = gltf_animation->samplers.values[samplerID];
                auto vsg_input = vsg_accessors[sampler->input.value];
                auto vsg_output = vsg_accessors[sampler->output.value];

                auto timeValues = vsg_input.cast<vsg::floatArray>();
                auto translationValues = vsg_output.cast<vsg::vec3Array>();

                if (timeValues && translationValues)
                {
                    size_t count = std::min(vsg_input->valueCount(), vsg_output->valueCount());

                    auto& translations = keyframes->positions;
                    translations.resize(count);

                    for (size_t i = 0; i < count; ++i)
                    {
                        const auto& t = translationValues->at(i);
                        translations[i].time = timeValues->at(i);
                        translations[i].value.set(t.x, t.y, t.z);
                    }
                }
                else
                {
                    vsg::warn("gltf::Builder::createAnimation(..) unsupported translation types. vsg_input = ", vsg_input, ", vsg_output = ", vsg_output);
                }
            }

            if (channels.rotation)
            {
                auto samplerID = channels.rotation->sampler.value;
                auto sampler = gltf_animation->samplers.values[samplerID];
                auto vsg_input = vsg_accessors[sampler->input.value];
                auto vsg_output = vsg_accessors[sampler->output.value];

                auto timeValues = vsg_input.cast<vsg::floatArray>();
                auto rotationValues = vsg_output.cast<vsg::vec4Array>();

                if (timeValues && rotationValues)
                {
                    size_t count = std::min(vsg_input->valueCount(), vsg_output->valueCount());

                    auto& rotations = keyframes->rotations;
                    rotations.resize(count);

                    for (size_t i = 0; i < count; ++i)
                    {
                        const auto& q = rotationValues->at(i);
                        rotations[i].time = timeValues->at(i);
                        rotations[i].value.set(q.x, q.y, q.z, q.w);
                    }
                }
                else
                {
                    vsg::warn("gltf::Builder::createAnimation(..) unsupported rotation types. vsg_input = ", vsg_input, ", vsg_output = ", vsg_output);
                }
            }

            if (channels.scale)
            {
                auto samplerID = channels.scale->sampler.value;
                auto sampler = gltf_animation->samplers.values[samplerID];
                auto vsg_input = vsg_accessors[sampler->input.value];
                auto vsg_output = vsg_accessors[sampler->output.value];

                auto timeValues = vsg_input.cast<vsg::floatArray>();
                auto scaleValues = vsg_output.cast<vsg::vec3Array>();

                if (timeValues && scaleValues)
                {
                    size_t count = std::min(vsg_input->valueCount(), vsg_output->valueCount());

                    auto& scales = keyframes->scales;
                    scales.resize(count);

                    for (size_t i = 0; i < count; ++i)
                    {
                        const auto& s = scaleValues->at(i);
                        scales[i].time = timeValues->at(i);
                        scales[i].value.set(s.x, s.y, s.z);
                    }
                }
                else
                {
                    vsg::warn("gltf::Builder::createAnimation(..) unsupported scale types. vsg_input = ", vsg_input, ", vsg_output = ", vsg_output);
                }
            }

            auto vsg_node = vsg_nodes[node_id];

            auto transformSampler = vsg::TransformSampler::create();
            transformSampler->name = node->name;
            transformSampler->keyframes = keyframes;
            transformSampler->object = vsg_node;

            if (auto mt = vsg_node.cast<vsg::MatrixTransform>())
            {
                vsg::decompose(mt->matrix, transformSampler->position, transformSampler->rotation, transformSampler->scale);
            }
            else if (auto joint = vsg_node.cast<vsg::Joint>())
            {
                vsg::decompose(joint->matrix, transformSampler->position, transformSampler->rotation, transformSampler->scale);
            }

            vsg_animation->samplers.push_back(transformSampler);
        }
    }

    return vsg_animation;
}

vsg::ref_ptr<vsg::Node> gltf::Builder::createNode(vsg::ref_ptr<gltf::Node> gltf_node, bool jointNode)
{
    vsg::ref_ptr<vsg::Node> vsg_node;

    vsg::ref_ptr<vsg::Light> vsg_light;
    if (auto khr_lights = gltf_node->extension<KHR_lights_punctual>("KHR_lights_punctual"))
    {
        auto id = khr_lights->light;
        if (id && id.value < vsg_lights.size())
        {
            vsg_light = vsg_lights[id.value];
        }
    }

    MeshExtras meshExtras;

    if (gltf_node->skin)
    {
        meshExtras.jointSampler = vsg_skins[gltf_node->skin.value];
    }

    vsg::ref_ptr<vsg::Node> vsg_mesh;
    if (gltf_node->mesh)
    {
        auto gltf_mesh = model->meshes.values[gltf_node->mesh.value];

        if (auto mesh_gpu_instancing = gltf_node->extension<EXT_mesh_gpu_instancing>("EXT_mesh_gpu_instancing"))
        {
            meshExtras.instancedAttributes = mesh_gpu_instancing->attributes;
        }

        MeshKey key{gltf_node->mesh, meshExtras};
        if (auto itr = vsg_meshes.find(key); itr != vsg_meshes.end())
        {
            vsg_mesh = itr->second;
        }
        else
        {
            vsg_mesh = vsg_meshes[key] = createMesh(gltf_mesh, meshExtras);
        }

    }

    bool isTransform = !(gltf_node->matrix.values.empty()) ||
                       !(gltf_node->rotation.values.empty()) ||
                       !(gltf_node->scale.values.empty()) ||
                       !(gltf_node->translation.values.empty());

    size_t numChildren = gltf_node->children.values.size();
    if (gltf_node->camera) ++numChildren;
    if (vsg_mesh) ++numChildren;
    if (vsg_light) ++numChildren;

    // glTF spec specifies any transform elements on a node that has skinned mesh should be ignored
    if (gltf_node->skin) isTransform = false;

    if (jointNode || isTransform)
    {
        vsg::ref_ptr<vsg::MatrixTransform> transform;

        if (jointNode) transform = vsg::Joint::create();
        else transform = vsg::MatrixTransform::create();

        if (gltf_node->camera) transform->addChild(vsg_cameras[gltf_node->camera.value]);
        if (vsg_light) transform->addChild(vsg_light);
        if (vsg_mesh) transform->addChild(vsg_mesh);

        if (gltf_node->matrix.values.size() == 16)
        {
            auto& m = gltf_node->matrix.values;
            transform->matrix.set(m[0], m[1], m[2], m[3],
                                  m[4], m[5], m[6], m[7],
                                  m[8], m[9], m[10], m[11],
                                  m[12], m[13], m[14], m[15]);
        }
        else
        {
            auto& t = gltf_node->translation.values;
            auto& r = gltf_node->rotation.values;
            auto& s = gltf_node->scale.values;

            vsg::dvec3 vsg_t(0.0, 0.0, 0.0);
            vsg::dquat vsg_r;
            vsg::dvec3 vsg_s(1.0, 1.0, 1.0);

            if (t.size() >= 3) vsg_t.set(t[0], t[1], t[2]);
            if (r.size() >= 4) vsg_r.set(r[0], r[1], r[2], r[3]);
            if (s.size() >= 3) vsg_s.set(s[0], s[1], s[2]);

            transform->matrix = vsg::translate(vsg_t) * vsg::rotate(vsg_r) * vsg::scale(vsg_s);
        }

        vsg_node = transform;
    }
    else if (numChildren > 1 || gltf_node->requireMetaData())
    {
        auto group = vsg::Group::create();

        if (gltf_node->camera) group->addChild(vsg_cameras[gltf_node->camera.value]);
        if (vsg_light) group->addChild(vsg_light);
        if (vsg_mesh) group->addChild(vsg_mesh);

        vsg_node = group;
    }
    else
    {
        if (gltf_node->camera)
            vsg_node = vsg_cameras[gltf_node->camera.value];
        else if (vsg_mesh)
            vsg_node = vsg_mesh;
        else if (vsg_light)
            vsg_node = vsg_light;
        else
            vsg_node = vsg::Group::create(); // TODO: single child so should this just point to the child?
    }

    assign_name_extras(*gltf_node, *vsg_node);


    return vsg_node;
}

void gltf::Builder::flattenTransforms(gltf::Node& node, const vsg::dmat4& inheritedTransform)
{
    vsg::dmat4 accumulatedTransform = inheritedTransform;

    vsg::dmat4 localMatrix;
    if (getTransform(node, localMatrix))
    {
        accumulatedTransform = accumulatedTransform * localMatrix;

        // clear node transform values so that they aren't reapplied.
        node.matrix.values.clear();
        node.rotation.values.clear();
        node.scale.values.clear();
        node.translation.values.clear();
    }

    if (node.camera)
    {
        vsg::info("TODO: need to flatten camera ", node.camera);
    }

    if (node.skin)
    {
        vsg::info("TODO: need to flatten skin ", node.skin);
    }

    auto inverse_accumulatedTransform = vsg::inverse(accumulatedTransform);

    if (node.mesh)
    {
        auto mesh = model->meshes.values[node.mesh.value];
        for (auto primitive : mesh->primitives.values)
        {
            if (auto position_itr = primitive->attributes.values.find("POSITION"); position_itr != primitive->attributes.values.end())
            {
                auto data = vsg_accessors[position_itr->second.value];
                auto vertices = data.cast<vsg::vec3Array>();

                for (auto& v : *vertices)
                {
                    v = accumulatedTransform * vsg::dvec3(v);
                }
            }
            if (auto normal_itr = primitive->attributes.values.find("NORMAL"); normal_itr != primitive->attributes.values.end())
            {
                auto data = vsg_accessors[normal_itr->second.value];
                auto normals = data.cast<vsg::vec3Array>();

                for (auto& n : *normals)
                {
                    n = vsg::dvec3(n) * inverse_accumulatedTransform;
                }
            }
        }
    }

    for (auto& id : node.children.values)
    {
        auto child = model->nodes.values[id.value];
        flattenTransforms(*child, accumulatedTransform);
    }
}

vsg::dbox gltf::Builder::computeBound(gltf::Mesh& mesh, MeshExtras& meshExtras, std::stack<vsg::dmat4>& matrices)
{
    vsg::dbox bounds;
    std::vector<vsg::dmat4> instanceMatrices;

    for (auto& prim : mesh.primitives.values)
    {
        vsg::ref_ptr<vsg::Data> vertices = getAttribute<vsg::Data>(prim->attributes, "POSITION");

        auto vec3_vertices = vertices.cast<vsg::vec3Array>();
        auto vec4_vertices = vertices.cast<vsg::vec4Array>();

        if (!vec3_vertices && !vec4_vertices) continue;

        if (meshExtras.instancedAttributes)
        {
            auto translations = getAttribute<vsg::vec3Array>(*meshExtras.instancedAttributes, "TRANSLATION");
            auto rotations = getAttribute<vsg::vec4Array>(*meshExtras.instancedAttributes, "ROTATION");
            auto scales = getAttribute<vsg::vec3Array>(*meshExtras.instancedAttributes, "SCALE");

            size_t instanceCount = 0;
            if (translations) instanceCount = std::max(instanceCount, translations->size());
            if (rotations) instanceCount = std::max(instanceCount, rotations->size());
            if (scales) instanceCount = std::max(instanceCount, scales->size());

            vsg::dmat4 parent;
            if (!matrices.empty()) parent = matrices.top();

            for (size_t i = 0; i < instanceCount; ++i)
            {
                vsg::dmat4 m = parent;
                if (translations && i < translations->size()) m = m * vsg::translate(vsg::dvec3(translations->at(i)));
                if (rotations && i < rotations->size())
                {
                    vsg::dvec4 v(rotations->at(i));
                    m = m * vsg::rotate(vsg::dquat(v.x, v.y, v.z, v.w));
                }
                if (scales && i < scales->size()) m = m * vsg::scale(vsg::dvec3(scales->at(i)));

                if (vec3_vertices)
                {
                    for (auto& v : *vec3_vertices)
                    {
                        bounds.add(m * vsg::dvec3(v));
                    }
                }
                else if (vec4_vertices)
                {
                    for (auto& v : *vec4_vertices)
                    {
                        bounds.add(m * vsg::dvec3(v.xyz));
                    }
                }
            }
        }
        else
        {
            if (matrices.empty())
            {
                if (vec3_vertices)
                {
                    for (auto& v : *vec3_vertices)
                    {
                        bounds.add(v);
                    }
                }
                else if (vec4_vertices)
                {
                    for (auto& v : *vec4_vertices)
                    {
                        bounds.add(v.xyz);
                    }
                }
            }
            else
            {
                const auto& m = matrices.top();
                if (vec3_vertices)
                {
                    for (auto& v : *vec3_vertices)
                    {
                        bounds.add(m * vsg::dvec3(v));
                    }
                }
                else if (vec4_vertices)
                {
                    for (auto& v : *vec4_vertices)
                    {
                        bounds.add(m * vsg::dvec3(v.xyz));
                    }
                }
            }
        }
    }

    return bounds;
}

vsg::dbox gltf::Builder::computeBound(gltf::Node& gltf_node, std::stack<vsg::dmat4>& matrices)
{
    vsg::dmat4 transform;
    bool has_transform = getTransform(gltf_node, transform);

    if (has_transform)
    {
        if (matrices.empty())
            matrices.push(transform);
        else
            matrices.push(matrices.top() * transform);
    }

    vsg::dbox bounds;
    if (gltf_node.mesh)
    {
        MeshExtras meshExtras;
        if (gltf_node.skin)
        {
            meshExtras.jointSampler = vsg_skins[gltf_node.skin.value];
        }

        vsg::ref_ptr<vsg::Node> vsg_mesh;
        if (gltf_node.mesh)
        {
            if (auto mesh_gpu_instancing = gltf_node.extension<EXT_mesh_gpu_instancing>("EXT_mesh_gpu_instancing"))
            {
                meshExtras.instancedAttributes = mesh_gpu_instancing->attributes;
            }
        }

        auto mesh = model->meshes.values[gltf_node.mesh.value];

        if (auto bb = computeBound(*(mesh), meshExtras, matrices)) bounds.add(bb);
    }

    for (auto& child : gltf_node.children.values)
    {
        if (auto bb = computeBound(*(model->nodes.values[child.value]), matrices)) bounds.add(bb);
    }

    if (has_transform) matrices.pop();

    return bounds;
}

vsg::dbox gltf::Builder::computeBound(gltf::Scene& scene, std::stack<vsg::dmat4>& matrices)
{
    vsg::dbox bounds;
    for (auto& id : scene.nodes.values)
    {
        if (id)
        {
            if (auto bb = computeBound(*(model->nodes.values[id.value]), matrices)) bounds.add(bb);
        }
    }
    return bounds;
}

vsg::ref_ptr<vsg::Node> gltf::Builder::createScene(vsg::ref_ptr<gltf::Scene> gltf_scene, bool requiresRootTransformNode, const vsg::dmat4& rootTransform)
{
    if (gltf_scene->nodes.values.empty())
    {
        vsg::warn("Cannot create scene graph from empty gltf::Scene.");
        return {};
    }

    vsg::Group::Children children;
    for (auto& id : gltf_scene->nodes.values)
    {
        if (vsg_nodes[id.value]) children.push_back(vsg_nodes[id.value]);
    }

    // add transform node if required
    if (requiresRootTransformNode)
    {
        auto transform = vsg::MatrixTransform::create(rootTransform);
        transform->children.swap(children);

        children.clear();
        children.push_back(transform);
    }

    // add animation group if required.
    if (!vsg_animations.empty())
    {
        auto animationGroup = vsg::AnimationGroup::create();
        animationGroup->animations = vsg_animations;

        animationGroup->children.swap(children);

        children.clear();
        children.push_back(animationGroup);
    }

    // All culling node if required.
    bool culling = vsg::value<bool>(true, gltf::culling, options) && (instanceNodeHint == vsg::Options::INSTANCE_NONE);
    if (culling)
    {
        // compute bounds from gltf data structures
        std::stack<vsg::dmat4> matrices;
        if (requiresRootTransformNode) matrices.push(rootTransform);
        auto bounds = computeBound(*gltf_scene, matrices);

        // fallback to using vsg::ComputeBounds visitor
        if (!bounds)
        {
            bounds = vsg::visit<vsg::ComputeBounds>(children).bounds;
        }

        if (bounds)
        {
            vsg::dsphere bs((bounds.max + bounds.min) * 0.5, vsg::length(bounds.max - bounds.min) * 0.5);
            if (children.size() == 1)
            {
                auto cullNode = vsg::CullNode::create(bs, children[0]);

                children.clear();
                children.push_back(cullNode);
            }
            else
            {
                auto cullGroup = vsg::CullGroup::create(bs);
                cullGroup->children.swap(children);

                children.clear();
                children.push_back(cullGroup);
            }
        }
    }

    if (children.empty()) return {};

    vsg::ref_ptr<vsg::Node> vsg_scene;
    if (children.size() == 1)
    {
        vsg_scene = children[0];
    }
    else
    {
        vsg_scene = vsg::Group::create(children.begin(), children.end());
    }

    // assign meta data
    assign_name_extras(*gltf_scene, *vsg_scene);

    return vsg_scene;
}

#ifdef vsgXchange_draco
template<typename T>
static bool CopyDracoAttributes(const draco::PointAttribute* draco_attribute, void* ptr, draco::PointIndex::ValueType num_points)
{
    T* dest_ptr = reinterpret_cast<T*>(ptr);

    auto num_components = draco_attribute->num_components();
    for (draco::PointIndex i(0); i < num_points; ++i)
    {
        auto index = draco_attribute->mapped_index(i);
        if (!draco_attribute->ConvertValue(index, num_components, dest_ptr)) return false;

        dest_ptr += num_components;
    }

    return true;
}
#endif

bool gltf::Builder::decodePrimitiveIfRequired(vsg::ref_ptr<gltf::Primitive> primitive)
{
    if (auto draco_mesh_compression = primitive->extension<KHR_draco_mesh_compression>("KHR_draco_mesh_compression"))
    {
#ifdef vsgXchange_draco
        if (draco_mesh_compression->bufferView.value > model->bufferViews.values.size())
        {
            vsg::warn("draco_mesh_compression() : draco_mesh_compression->bufferView.value > model->bufferViews.values.size(), draco_mesh_compression->bufferView.value = ", draco_mesh_compression->bufferView.value, ", model->bufferViews.values.size() = ", model->bufferViews.values.size());
            return false;
        }

        auto& bufferView = model->bufferViews.values[draco_mesh_compression->bufferView.value];

        if (bufferView->buffer.value > model->buffers.values.size())
        {
            vsg::warn("draco_mesh_compression() : bufferView->buffer.value > model->buffers.values.size(), draco_mesh_compression->bufferView.value = ", draco_mesh_compression->bufferView.value, ", model->buffers.values.size() = ", model->buffers.values.size());
            return false;
        }

        auto& buffer = model->buffers.values[bufferView->buffer.value];

        if (!buffer->data)
        {
            vsg::warn("draco_mesh_compression() : buffer->data = ", buffer->data);
            return false;
        }

        if ((bufferView->byteOffset + bufferView->byteLength) > buffer->data->dataSize())
        {
            vsg::warn("draco_mesh_compression() : bufferView too large of data, >data = ", buffer->data, ", data->dataSize() = ", buffer->data->dataSize(), ", bufferView->byteOffset = ", bufferView->byteOffset, ", bufferView->byteLength = ", bufferView->byteLength);
            return false;
        }

        auto bufferViewData = static_cast<const char*>(buffer->data->dataPointer()) + bufferView->byteOffset;
        auto bufferViewSize = bufferView->byteLength;

        draco::DecoderBuffer decodeBuffer;
        decodeBuffer.Init(bufferViewData, bufferViewSize);

        draco::Decoder decoder;
        auto result = decoder.DecodeMeshFromBuffer(&decodeBuffer);

        auto& mesh = result.value();
        auto num_points = mesh->num_points();

        // process indices
        if (primitive->indices)
        {
            auto& indices = model->accessors.values[primitive->indices.value];

            // set the indices bufferView to the what will be the index value of bufferView to be created for the indices
            indices->bufferView.value = static_cast<uint32_t>(model->bufferViews.values.size());

            // hardwire to uint32_t for now
            uint32_t componentSize = (num_points < 65536) ? 2 : 4;
            uint32_t count = mesh->num_faces() * 3;

            // set up BufferView for the indices
            auto indexBufferView = gltf::BufferView::create();
            indexBufferView->buffer.value = static_cast<uint32_t>(model->buffers.values.size());
            indexBufferView->byteOffset = 0;
            indexBufferView->byteLength = count * componentSize;
            model->bufferViews.values.push_back(indexBufferView);

            // set up Buffer for the indices
            auto indexBuffer = gltf::Buffer::create();
            indexBuffer->byteLength = indexBufferView->byteLength;
            indexBuffer->data = vsg::ubyteArray::create(indexBuffer->byteLength);
            model->buffers.values.push_back(indexBuffer);

            if (componentSize == sizeof(draco::PointIndex))
            {
                indices->componentType = COMPONENT_TYPE_UNSIGNED_INT;
                indices->count = count;

                // compatible size so can just copy data directly
                memcpy(indexBuffer->data->dataPointer(), &(mesh->face(draco::FaceIndex(0)))[0], indexBuffer->byteLength);
            }
            else
            {
                indices->componentType = COMPONENT_TYPE_UNSIGNED_SHORT;
                indices->count = count;

                // copy data across value by value converting to ushort type
                uint16_t* dest = static_cast<uint16_t*>(indexBuffer->data->dataPointer());
                for (draco::FaceIndex i(0); i < mesh->num_faces(); ++i)
                {
                    const auto& face = mesh->face(i);
                    *(dest++) = static_cast<uint16_t>(face[0].value());
                    *(dest++) = static_cast<uint16_t>(face[1].value());
                    *(dest++) = static_cast<uint16_t>(face[2].value());
                }
            }
        }

        auto& draco_attributes = draco_mesh_compression->attributes.values;
        auto& primitive_attributes = primitive->attributes.values;

        for (auto& [name, id] : draco_attributes)
        {
            if (auto itr = primitive_attributes.find(name); itr != primitive_attributes.end())
            {
                auto& primitive_attribute = *itr;

                const auto draco_attribute = mesh->GetAttributeByUniqueId(id.value);
                auto& accessor = model->accessors.values[primitive_attribute.second.value];

                // update the attribute accessor to the decode entry
                accessor->bufferView.value = static_cast<uint32_t>(model->bufferViews.values.size());
                accessor->count = num_points;

                auto dataProperties = accessor->getDataProperties();
                uint32_t valueSize = dataProperties.componentSize * dataProperties.componentCount;

                // allocate buffer and bufferView for decoded attribute
                auto attributeBufferView = gltf::BufferView::create();
                attributeBufferView->buffer.value = static_cast<uint32_t>(model->buffers.values.size());
                attributeBufferView->byteLength = num_points * valueSize;
                attributeBufferView->byteOffset = draco_attribute->byte_offset();
                attributeBufferView->byteStride = draco_attribute->byte_stride();
                model->bufferViews.values.push_back(attributeBufferView);

                auto attributeBuffer = gltf::Buffer::create();
                attributeBuffer->byteLength = attributeBufferView->byteLength;
                attributeBuffer->data = vsg::ubyteArray::create(attributeBuffer->byteLength);
                model->buffers.values.push_back(attributeBuffer);

                auto* ptr = attributeBuffer->data->dataPointer();

                // TODO get the attributes from the draco mesh.
                switch (accessor->componentType)
                {
                case (COMPONENT_TYPE_BYTE):
                    CopyDracoAttributes<int8_t>(draco_attribute, ptr, num_points);
                    break;
                case (COMPONENT_TYPE_UNSIGNED_BYTE):
                    CopyDracoAttributes<uint8_t>(draco_attribute, ptr, num_points);
                    break;
                case (COMPONENT_TYPE_SHORT):
                    CopyDracoAttributes<int16_t>(draco_attribute, ptr, num_points);
                    break;
                case (COMPONENT_TYPE_UNSIGNED_SHORT):
                    CopyDracoAttributes<uint16_t>(draco_attribute, ptr, num_points);
                    break;
                case (COMPONENT_TYPE_INT):
                    CopyDracoAttributes<int32_t>(draco_attribute, ptr, num_points);
                    break;
                case (COMPONENT_TYPE_UNSIGNED_INT):
                    CopyDracoAttributes<uint32_t>(draco_attribute, ptr, num_points);
                    break;
                case (COMPONENT_TYPE_FLOAT):
                    CopyDracoAttributes<float>(draco_attribute, ptr, num_points);
                    break;
                case (COMPONENT_TYPE_DOUBLE):
                    CopyDracoAttributes<double>(draco_attribute, ptr, num_points);
                    break;
                default:
                    vsg::info("unsupported type ", dataProperties.componentType);
                    break;
                }
            }
        }

        return true;
#else
        vsg::info("Primitive draco_mesh_compression = ", draco_mesh_compression, " not supported.");
        return false;
#endif
    }
    return true;
}

vsg::ref_ptr<vsg::ShaderSet> gltf::Builder::getOrCreatePbrShaderSet()
{
    if (pbrShaderSet) return pbrShaderSet;

    pbrShaderSet = vsg::createPhysicsBasedRenderingShaderSet(options);
    if (sharedObjects) sharedObjects->share(pbrShaderSet);

    return pbrShaderSet;
}

vsg::ref_ptr<vsg::ShaderSet> gltf::Builder::getOrCreateFlatShaderSet()
{
    if (flatShaderSet) return flatShaderSet;

    flatShaderSet = vsg::createFlatShadedShaderSet(options);
    if (sharedObjects) sharedObjects->share(flatShaderSet);

    return flatShaderSet;
}

vsg::ref_ptr<vsg::Object> gltf::Builder::createSceneGraph(vsg::ref_ptr<gltf::glTF> in_model, vsg::ref_ptr<const vsg::Options> in_options)
{
    model = in_model;
    if (!model) return {};

    if (in_options) options = in_options;

    std::string shared_objects = vsg::value<std::string>("", gltf::shared_objects, options);
    if (shared_objects == "inherit")
    {
        if (options) sharedObjects = options->sharedObjects;
    }
    else if (shared_objects == "local")
    {
        sharedObjects = vsg::SharedObjects::create();
    }
    else if (shared_objects != "none")
    {
        if (options) sharedObjects = options->sharedObjects;
        if (!sharedObjects) sharedObjects = vsg::SharedObjects::create();
    }

    instanceNodeHint = options ? options->instanceNodeHint : vsg::Options::INSTANCE_NONE;
    cloneAccessors = vsg::value<bool>(cloneAccessors, gltf::clone_accessors, options);
    maxAnisotropy = vsg::value<float>(maxAnisotropy, gltf::maxAnisotropy, options);

    optimize_mesh = vsg::value<bool>(optimize_mesh, gltf::optimize_mesh, options);
    quantization = vsg::value<float>(quantization, gltf::quantization, options);

    build_meshlets = vsg::value<bool>(build_meshlets, gltf::build_meshlets, options);
    build_spatial_meshlets = vsg::value<bool>(build_spatial_meshlets, gltf::build_spatial_meshlets, options);
    meshlet_min_triangles = vsg::value<uint32_t>(meshlet_min_triangles, gltf::meshlet_min_triangles, options);
    meshlet_max_triangles = vsg::value<uint32_t>(meshlet_max_triangles, gltf::meshlet_max_triangles, options);
    meshlet_max_vertices = vsg::value<uint32_t>(meshlet_max_vertices, gltf::meshlet_max_vertices, options);
    meshlet_cone_weight = vsg::value<float>(meshlet_cone_weight, gltf::meshlet_cone_weight, options);
    meshlet_fill_weight = vsg::value<float>(meshlet_fill_weight, gltf::meshlet_fill_weight, options);
    packed_vertices = vsg::value<bool>(packed_vertices, gltf::packed_vertices, options);

    vsg::debug("gltf::Builder::createSceneGraph(..) shared_objects = ", shared_objects, ", sharedObjects = ", sharedObjects);

    // TODO: need to check that the glTF model is suitable for use of InstanceNode/InstanceDraw

    // vsg::info("gltf::Builder::createSceneGraph() instanceNodeHint = ", instanceNodeHint);

    vsg::CoordinateConvention destination_coordinateConvention = vsg::CoordinateConvention::Z_UP;
    if (options) destination_coordinateConvention = options->sceneCoordinateConvention;

    vsg::dmat4 rootTransform;
    bool requiresRootTransformNode = vsg::transform(source_coordinateConvention, destination_coordinateConvention, rootTransform);

    if (!default_material)
    {
        default_material = vsg::DescriptorConfigurator::create();
        default_material->shaderSet = getOrCreatePbrShaderSet();

        auto pbrMaterialValue = vsg::PbrMaterialValue::create();
        auto& pbrMaterial = pbrMaterialValue->value();

        // defaults make surface grey and washed out, so reset them to provide something closer to glTF example viewer.
        pbrMaterial.metallicFactor = 0.0f;
        pbrMaterial.roughnessFactor = 0.0f;

        default_material->assignDescriptor("material", pbrMaterialValue);
    }

    geometryHints = vsg::ShaderSet::NO_PREFERENCE;
    if (flatShaderSet) geometryHints = geometryHints | flatShaderSet->geometryHints;
    if (pbrShaderSet) geometryHints = geometryHints | pbrShaderSet->geometryHints;

    if ((geometryHints & vsg::ShaderSet::MESHLETS) != 0)
    {
        build_meshlets = true;
    }

    for (size_t mi = 0; mi < model->meshes.values.size(); ++mi)
    {
        auto mesh = model->meshes.values[mi];
        for (auto primitive : mesh->primitives.values)
        {
            if (!decodePrimitiveIfRequired(primitive))
            {
#ifdef vsgXchange_draco
                vsg::warn("Failed to do draco decompression.");
#else
                vsg::warn("Reqires draco decompression but no support available.");
#endif
                return {};
            }
        }
    }

    vsg_buffers.resize(model->buffers.values.size());
    for (size_t bi = 0; bi < model->buffers.values.size(); ++bi)
    {
        vsg_buffers[bi] = createBuffer(model->buffers.values[bi]);
    }

    vsg_bufferViews.resize(model->bufferViews.values.size());
    for (size_t bvi = 0; bvi < model->bufferViews.values.size(); ++bvi)
    {
        vsg_bufferViews[bvi] = createBufferView(model->bufferViews.values[bvi]);
    }

    vsg_accessors.resize(model->accessors.values.size());
    for (size_t ai = 0; ai < model->accessors.values.size(); ++ai)
    {
        vsg_accessors[ai] = createAccessor(model->accessors.values[ai]);
    }

    if (instanceNodeHint != vsg::Options::INSTANCE_NONE)
    {
        requiresRootTransformNode = false;
        //vsg::info("Need to flatten all transforms");

        for (size_t sci = 0; sci < model->scenes.values.size(); ++sci)
        {
            auto gltf_scene = model->scenes.values[sci];
            for (auto& id : gltf_scene->nodes.values)
            {
                flattenTransforms(*(model->nodes.values[id.value]), rootTransform);
            }
        }
    }

    // vsg::info("create cameras = ", model->cameras.values.size());
    vsg_cameras.resize(model->cameras.values.size());
    for (size_t ci = 0; ci < model->cameras.values.size(); ++ci)
    {
        vsg_cameras[ci] = createCamera(model->cameras.values[ci]);
    }

    // set which nodes are joints
    vsg_joints.resize(model->nodes.values.size(), false);
    for (size_t si = 0; si < model->skins.values.size(); ++si)
    {
        auto& gltf_skin = model->skins.values[si];
        for (auto joint : gltf_skin->joints.values)
        {
            vsg_joints[joint.value] = true;
        }
    }

    // vsg::info("create samplers = ", model->samplers.values.size());
    vsg_samplers.resize(model->samplers.values.size());
    std::vector<uint32_t> maxDimensions(model->samplers.values.size(), 0);
    for (size_t sai = 0; sai < model->samplers.values.size(); ++sai)
    {
        vsg_samplers[sai] = createSampler(model->samplers.values[sai]);
    }

    // vsg::info("create images = ", model->images.values.size());
    vsg_images.resize(model->images.values.size());
    for (size_t ii = 0; ii < model->images.values.size(); ++ii)
    {
        if (model->images.values[ii]) vsg_images[ii] = createImage(model->images.values[ii]);
    }

    // vsg::info("create textures = ", model->textures.values.size());
    vsg_textures.resize(model->textures.values.size());
    for (size_t ti = 0; ti < model->textures.values.size(); ++ti)
    {
        auto& gltf_texture = model->textures.values[ti];
        auto& si = vsg_textures[ti] = createTexture(gltf_texture);

        if (si.sampler && si.image)
        {
            auto& maxDimension = maxDimensions[gltf_texture->sampler.value];
            if (si.image->width() > maxDimension) maxDimension = si.image->width();
            if (si.image->height() > maxDimension) maxDimension = si.image->height();
            if (si.image->depth() > maxDimension) maxDimension = si.image->depth();
        }
    }

    // reset the maxLod's to the be appropriate for the dimensions of the images being used.
    for (size_t sai = 0; sai < model->samplers.values.size(); ++sai)
    {
        float maxLod = std::floor(std::log2f(static_cast<float>(maxDimensions[sai])));
        if (vsg_samplers[sai]->maxLod > maxLod)
        {
            vsg_samplers[sai]->maxLod = maxLod;
        }
    }

    // vsg::info("create materials = ", model->materials.values.size());
    vsg_materials.resize(model->materials.values.size());
    for (size_t mi = 0; mi < model->materials.values.size(); ++mi)
    {
        vsg_materials[mi] = createMaterial(model->materials.values[mi]);
    }

    if (auto khr_lights = model->extension<KHR_lights_punctual>("KHR_lights_punctual"))
    {
        vsg_lights.resize(khr_lights->lights.values.size());
        for (size_t li = 0; li < khr_lights->lights.values.size(); ++li)
        {
            vsg_lights[li] = createLight(khr_lights->lights.values[li]);
        }
    }

    //vsg::info("create skins = ", model->skins.values.size(), ", model->nodes.values.size() = ", model->nodes.values.size());
    vsg_skins.resize(model->skins.values.size());
    for (size_t si = 0; si < model->skins.values.size(); ++si)
    {
        auto& gltf_skin = model->skins.values[si];

        auto jointSampler = vsg::JointSampler::create();
        jointSampler->jointMatrices = vsg::mat4Array::create(gltf_skin->joints.values.size());
        jointSampler->jointMatrices->properties.dataVariance = vsg::DYNAMIC_DATA;
        jointSampler->offsetMatrices.resize(gltf_skin->joints.values.size());

        auto& offsetMatrices = jointSampler->offsetMatrices;
        auto inverseBindMatrices = vsg_accessors[gltf_skin->inverseBindMatrices.value];
        if (auto floatMatrices = inverseBindMatrices.cast<vsg::mat4Array>())
        {
            for (size_t i = 0; i < gltf_skin->joints.values.size(); ++i)
            {
                offsetMatrices[i] = floatMatrices->at(i);
            }
        }
        else if (auto doubleMatrices = inverseBindMatrices.cast<vsg::dmat4Array>())
        {
            for (size_t i = 0; i < gltf_skin->joints.values.size(); ++i)
            {
                offsetMatrices[i] = doubleMatrices->at(i);
            }
        }

        //vsg::info("skin inverseBindMatrices = ", inverseBindMatrices, ", gltf_skin->joints.values.size() = ", gltf_skin->joints.values.size() );

        vsg_skins[si] = jointSampler;
        assign_name_extras(*gltf_skin, *jointSampler);
    }

    // vsg::info("create nodes = ", model->nodes.values.size());
    vsg_nodes.resize(model->nodes.values.size());
    for (size_t ni = 0; ni < model->nodes.values.size(); ++ni)
    {
        vsg_nodes[ni] = createNode(model->nodes.values[ni], vsg_joints[ni]);
    }

    std::map<uint32_t, uint32_t> parentMap;

    using Parents = std::vector<uint32_t>;
    using ParentsList = std::list<Parents>;

    auto getParents = [&](uint32_t id) -> Parents
    {
        Parents parents;
        parents.push_back(id);
        do
        {
            auto itr = parentMap.find(id);
            if (itr == parentMap.end()) break;

            id = itr->second;
            parents.insert(parents.begin(), id);

        } while(true);

        return parents;
    };

    auto getNumSharedParent = [](const ParentsList& parentsList) -> uint32_t
    {
        if (parentsList.empty()) return 0;

        auto itr = parentsList.begin();
        size_t minLength = itr->size();
        ++itr;

        for(; itr != parentsList.end(); ++itr)
        {
            minLength = std::min(minLength, itr->size());
        }

        if (minLength==0) return 0;

        for(size_t i=0; i<minLength; ++i)
        {
            size_t matched = 1;

            itr = parentsList.begin();
            uint32_t id = (*itr++)[i];
            for(; itr != parentsList.end(); ++itr) if (id==(*itr)[i]) ++matched;

            if (matched!=parentsList.size()) return i;
        }

        return minLength;
    };

    for (size_t ni = 0; ni < model->nodes.values.size(); ++ni)
    {
        auto& gltf_node = model->nodes.values[ni];
        for (auto& id : gltf_node->children.values) parentMap[id.value] = static_cast<uint32_t>(ni);

        if (!gltf_node->children.values.empty())
        {
            if (auto vsg_group = vsg_nodes[ni].cast<vsg::Group>())
            {
                for (auto id : gltf_node->children.values)
                {
                    if (auto vsg_child = vsg_nodes[id.value])
                        vsg_group->addChild(vsg_child);
                    else
                        vsg::info("Unassigned vsg_child");
                }
            }
            else
            {
                vsg::warn("childnre not assign model->nodes.values[", ni, "] -> vsg_nodes[", ni, "] = ", vsg_nodes[ni]);
            }
        }
    }

    std::map<vsg::Joint*, unsigned int> jointMapping;

    for (size_t ni = 0; ni < model->nodes.values.size(); ++ni)
    {
        auto& gltf_node = model->nodes.values[ni];
        if (gltf_node->skin)
        {
            uint32_t si = gltf_node->skin.value;
            auto& gltf_skin = model->skins.values[si];
            auto& vsg_skin = vsg_skins[si];

            for (size_t i = 0; i < gltf_skin->joints.values.size(); ++i)
            {
                if (auto joint = vsg_nodes[gltf_skin->joints.values[i].value].cast<vsg::Joint>())
                {
                    if (auto itr = jointMapping.find(joint.get()); itr == jointMapping.end())
                    {
                        unsigned int index = static_cast<unsigned int>(jointMapping.size());
                        joint->index = index;
                        jointMapping[joint.get()] = index;
                    }
                    vsg_skin->jointMap[joint->index] = i;
                }
                else
                {
                    vsg::warn("gltf::Builder::createSceneGraph() node in joints list is not a vsg::Joint ", vsg_nodes[gltf_skin->joints.values[i].value]);
                }
            }

            // TODO: figure out shared nodePath between gltf_node and the joints in the gltf_skin
            ParentsList parentalPaths;

            // add path to node
            parentalPaths.push_back(getParents(ni));

            // add path to skeleton
            if (gltf_skin->skeleton)
            {
                parentalPaths.push_back(getParents(gltf_skin->skeleton.value));
            }

            // add paths to joints
            ParentsList jointPaths;
            for (size_t i = 0; i < gltf_skin->joints.values.size(); ++i)
            {
                jointPaths.push_back(getParents(gltf_skin->joints.values[i].value));
            }

            for(const auto& parents : jointPaths)
            {
                parentalPaths.push_back(parents);
            }

            // TODO:
            // 1. set the JointSampler's subgraph to the shared root for joints
            // 2. set the Jointsampler's nodePath to the shared

            vsg::info("\n\ngltf_skin->joints.values = ", gltf_skin->joints.values);

            auto rootPostion = getNumSharedParent(parentalPaths);
            auto jointsRootPostion = getNumSharedParent(jointPaths);

            vsg::info("    rootPostion = ", rootPostion);
            vsg::info("    jointsRootPostion = ", jointsRootPostion);

            if (jointsRootPostion > 0)
            {
                const auto& firstJoint = jointPaths.front();
                auto jointsRoot = firstJoint[jointsRootPostion-1];
                vsg::info("gltf_skin->skeleton.value = ", gltf_skin->skeleton.value, ", jointsRootPostion = ", jointsRootPostion, ", jointsRoot = ", jointsRoot);

                if (jointsRootPostion > rootPostion+1)
                {
                    for(uint32_t i=rootPostion; i<jointsRootPostion-1; ++i)
                    {
                        vsg::info("Adding ", firstJoint[i], " to nodePath");
                        vsg_skin->nodePath.push_back(vsg_nodes[firstJoint[i]]);
                    }
                }

                vsg_skin->subgraph = vsg_nodes[jointsRoot];

                vsg::info("vsg_skin->nodePath = ", vsg_skin->nodePath, " ");
            }
            else
            {
                std::set<uint32_t> roots;
                for(auto& paths : jointPaths)
                {
                    roots.insert(paths.front());
                }

                if (roots.size()==1)
                {
                    uint32_t id = *roots.begin();
                    vsg_skin->subgraph = vsg_nodes[id];
                }
                else
                {
                    auto group = vsg::Group::create();
                    for(auto id : roots)
                    {
                        group->addChild(vsg_nodes[id]);
                    }
                    vsg_skin->subgraph = group;
                }
            }

            vsg::info("jointPaths");
            for(auto& paths : jointPaths)
            {
                vsg::info("    ", paths);
            }

            vsg::info("parent of skinned node ni = ", ni, ", si = ", si, " getNumSharedParent = ", getNumSharedParent(parentalPaths), " jointPaths getNumSharedParent = ", getNumSharedParent(jointPaths));
            for(auto& paths : parentalPaths)
            {
                vsg::info("    ", paths);
            }

        }
    }
#if 0
    for (size_t si = 0; si < model->skins.values.size(); ++si)
    {
        auto& gltf_skin = model->skins.values[si];
        auto& vsg_skin = vsg_skins[si];

        for (size_t i = 0; i < gltf_skin->joints.values.size(); ++i)
        {
            if (auto joint = vsg_nodes[gltf_skin->joints.values[i].value].cast<vsg::Joint>())
            {
                if (auto itr = jointMapping.find(joint.get()); itr == jointMapping.end())
                {
                    unsigned int index = static_cast<unsigned int>(jointMapping.size());
                    joint->index = index;
                    jointMapping[joint.get()] = index;
                }
                vsg_skin->jointMap[joint->index] = i;
            }
            else
            {
                vsg::warn("gltf::Builder::createSceneGraph() node in joints list is not a vsg::Joint ", vsg_nodes[gltf_skin->joints.values[i].value]);
            }
        }

        if (gltf_skin->skeleton)
        {
            vsg_skins[si]->subgraph = vsg_nodes[gltf_skin->skeleton.value];
        }
        else if (!gltf_skin->joints.values.empty())
        {

            struct FindChildren : public vsg::ConstVisitor
            {
                std::set<const vsg::Node*> children;
                void apply(const vsg::Node& node) override
                {
                    children.insert(&node);
                    node.traverse(*this);
                }
            } findChildren;

            for (size_t i = 0; i < gltf_skin->joints.values.size(); ++i)
            {
                vsg_nodes[gltf_skin->joints.values[i].value]->traverse(findChildren);
            }

            vsg::Group::Children roots;
            for (size_t i = 0; i < gltf_skin->joints.values.size(); ++i)
            {
                auto node = vsg_nodes[gltf_skin->joints.values[i].value];
                if (findChildren.children.count(node.get())==0) roots.push_back(node);
            }

            if (roots.size()==1)
            {
                vsg_skins[si]->subgraph = roots[0];
            }
            else if (!roots.empty())
            {
                vsg_skins[si]->subgraph = vsg::Group::create(roots.begin(), roots.end());
            }
            else
            {
                vsg::info("gltf::Builder::createSceneGraph() no roots found in skin.");
            }
        }
    }
#endif

    // set up animations
    vsg_animations.resize(model->animations.values.size());
    for (size_t ai = 0; ai < model->animations.values.size(); ++ai)
    {
        vsg_animations[ai] = createAnimation(model->animations.values[ai]);

        // for now just add JointSampler to all animations, do need to check that animation is associted with samplers joints.
        for (auto& jointSampler : vsg_skins)
        {
            vsg_animations[ai]->samplers.push_back(jointSampler);
        }
    }

    // vsg::info("scene = ", model->scene);
    // vsg::info("scenes = ", model->scenes.values.size());

    vsg_scenes.resize(model->scenes.values.size());
    for (size_t sci = 0; sci < model->scenes.values.size(); ++sci)
    {
        vsg_scenes[sci] = createScene(model->scenes.values[sci], requiresRootTransformNode, rootTransform);
    }

    // create root node
    if (vsg_scenes.size() > 1)
    {
        auto vsg_switch = vsg::Switch::create();
        for (size_t sci = 0; sci < model->scenes.values.size(); ++sci)
        {
            auto& vsg_scene = vsg_scenes[sci];
            vsg_switch->addChild(true, vsg_scene);
        }

        vsg_switch->setSingleChildOn(model->scene.value);

        // vsg::info("Created a scenes with a switch");

        return vsg_switch;
    }
    else if (vsg_scenes.size() == 1)
    {
        // vsg::info("Created a single scene");
        return vsg_scenes.front();
    }
    else
    {
        vsg::info("Empty scene");
        return {};
    }
}
