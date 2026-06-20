#include "backend/vulkan_glfw_backend.hpp"

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace zgui {
namespace {

struct QueueFamilyIndices {
    std::optional<std::uint32_t> graphics;
    std::optional<std::uint32_t> present;

    [[nodiscard]] bool complete() const noexcept {
        return graphics.has_value() && present.has_value();
    }
};

struct SwapchainSupport {
    VkSurfaceCapabilitiesKHR capabilities {};
    std::vector<VkSurfaceFormatKHR> formats;
    std::vector<VkPresentModeKHR> present_modes;
};

struct Vertex {
    float x = 0.0f;
    float y = 0.0f;
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
    float u = 0.5f;
    float v = 0.5f;
    float local_x = 0.0f;
    float local_y = 0.0f;
    float rect_width = 0.0f;
    float rect_height = 0.0f;
    float radius = 0.0f;
    float mode = 0.0f;
};

struct DrawBatch {
    Rect clip;
    std::uint32_t texture_id = 0;
    std::uint32_t first_vertex = 0;
    std::uint32_t vertex_count = 0;
};

struct PreparedDrawData {
    std::vector<Vertex> vertices;
    std::vector<DrawBatch> batches;
};

struct TextureSlot {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
    std::uint32_t width = 1;
    std::uint32_t height = 1;
};

struct BackendTextResources {
    FontBook book;
    FontAtlas atlas;
};

constexpr std::uint32_t white_texture_pixel_x = 0;
constexpr std::uint32_t white_texture_pixel_y = 0;
constexpr float backend_text_line_height = 16.0f;
constexpr std::uint32_t max_texture_slots = 16;

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void require_glfw(bool condition, const char* message) {
    if (condition) {
        return;
    }
    const char* description = nullptr;
    const int code = glfwGetError(&description);
    std::string full_message = message;
    if (description != nullptr) {
        full_message += ": ";
        full_message += description;
    } else if (code != GLFW_NO_ERROR) {
        full_message += ": GLFW error ";
        full_message += std::to_string(code);
    }
    throw std::runtime_error(full_message);
}

void configure_glfw_platform() {
#if defined(GLFW_PLATFORM) && defined(GLFW_PLATFORM_X11)
    if (std::getenv("DISPLAY") != nullptr) {
        glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
    }
#endif
}

Vec2 framebuffer_cursor_position(GLFWwindow* window) {
    double cursor_x = 0.0;
    double cursor_y = 0.0;
    int window_width = 0;
    int window_height = 0;
    int framebuffer_width = 0;
    int framebuffer_height = 0;
    glfwGetCursorPos(window, &cursor_x, &cursor_y);
    glfwGetWindowSize(window, &window_width, &window_height);
    glfwGetFramebufferSize(window, &framebuffer_width, &framebuffer_height);
    const float scale_x = window_width > 0 ? static_cast<float>(framebuffer_width) / static_cast<float>(window_width) : 1.0f;
    const float scale_y = window_height > 0 ? static_cast<float>(framebuffer_height) / static_cast<float>(window_height) : 1.0f;
    return {static_cast<float>(cursor_x) * scale_x, static_cast<float>(cursor_y) * scale_y};
}

std::vector<char> read_file(const std::string& path) {
    std::ifstream file(path, std::ios::ate | std::ios::binary);
    require(file.is_open(), ("Failed to open shader: " + path).c_str());
    const auto size = file.tellg();
    require(size >= 0, "Failed to read shader size");
    std::vector<char> buffer(static_cast<std::size_t>(size));
    file.seekg(0);
    file.read(buffer.data(), size);
    return buffer;
}

QueueFamilyIndices find_queue_families(VkPhysicalDevice device, VkSurfaceKHR surface) {
    QueueFamilyIndices indices;
    std::uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(device, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(device, &count, families.data());

    for (std::uint32_t index = 0; index < count; ++index) {
        if ((families[index].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0) {
            indices.graphics = index;
        }
        VkBool32 present_supported = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(device, index, surface, &present_supported);
        if (present_supported == VK_TRUE) {
            indices.present = index;
        }
        if (indices.complete()) {
            break;
        }
    }
    return indices;
}

SwapchainSupport query_swapchain_support(VkPhysicalDevice device, VkSurfaceKHR surface) {
    SwapchainSupport support;
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(device, surface, &support.capabilities);

    std::uint32_t format_count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(device, surface, &format_count, nullptr);
    support.formats.resize(format_count);
    if (format_count > 0) {
        vkGetPhysicalDeviceSurfaceFormatsKHR(device, surface, &format_count, support.formats.data());
    }

    std::uint32_t present_count = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(device, surface, &present_count, nullptr);
    support.present_modes.resize(present_count);
    if (present_count > 0) {
        vkGetPhysicalDeviceSurfacePresentModesKHR(device, surface, &present_count, support.present_modes.data());
    }
    return support;
}

bool device_supports_swapchain(VkPhysicalDevice device) {
    std::uint32_t extension_count = 0;
    vkEnumerateDeviceExtensionProperties(device, nullptr, &extension_count, nullptr);
    std::vector<VkExtensionProperties> extensions(extension_count);
    vkEnumerateDeviceExtensionProperties(device, nullptr, &extension_count, extensions.data());
    return std::any_of(extensions.begin(), extensions.end(), [](const VkExtensionProperties& extension) {
        return std::strcmp(extension.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0;
    });
}

VkSurfaceFormatKHR choose_surface_format(const std::vector<VkSurfaceFormatKHR>& formats) {
    for (const auto& format : formats) {
        if (format.format == VK_FORMAT_B8G8R8A8_SRGB && format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            return format;
        }
    }
    return formats.front();
}

VkPresentModeKHR choose_present_mode(const std::vector<VkPresentModeKHR>& modes, bool vsync) {
    if (!vsync) {
        for (const auto mode : modes) {
            if (mode == VK_PRESENT_MODE_MAILBOX_KHR) {
                return mode;
            }
        }
    }
    return VK_PRESENT_MODE_FIFO_KHR;
}

VkExtent2D choose_extent(const VkSurfaceCapabilitiesKHR& capabilities, GLFWwindow* window) {
    if (capabilities.currentExtent.width != std::numeric_limits<std::uint32_t>::max()) {
        return capabilities.currentExtent;
    }
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(window, &width, &height);
    return {
        std::clamp(static_cast<std::uint32_t>(std::max(width, 0)), capabilities.minImageExtent.width, capabilities.maxImageExtent.width),
        std::clamp(static_cast<std::uint32_t>(std::max(height, 0)), capabilities.minImageExtent.height, capabilities.maxImageExtent.height),
    };
}

std::uint32_t find_memory_type(VkPhysicalDevice physical_device, std::uint32_t type_filter, VkMemoryPropertyFlags properties) {
    VkPhysicalDeviceMemoryProperties memory_properties {};
    vkGetPhysicalDeviceMemoryProperties(physical_device, &memory_properties);
    for (std::uint32_t i = 0; i < memory_properties.memoryTypeCount; ++i) {
        if ((type_filter & (1u << i)) != 0 && (memory_properties.memoryTypes[i].propertyFlags & properties) == properties) {
            return i;
        }
    }
    throw std::runtime_error("Failed to find suitable Vulkan memory type");
}

void create_buffer(
    VkPhysicalDevice physical_device,
    VkDevice device,
    VkDeviceSize size,
    VkBufferUsageFlags usage,
    VkMemoryPropertyFlags properties,
    VkBuffer& buffer,
    VkDeviceMemory& memory) {
    VkBufferCreateInfo buffer_info {};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = size;
    buffer_info.usage = usage;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    require(vkCreateBuffer(device, &buffer_info, nullptr, &buffer) == VK_SUCCESS, "Failed to create Vulkan buffer");

    VkMemoryRequirements requirements {};
    vkGetBufferMemoryRequirements(device, buffer, &requirements);
    VkMemoryAllocateInfo alloc_info {};
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = requirements.size;
    alloc_info.memoryTypeIndex = find_memory_type(physical_device, requirements.memoryTypeBits, properties);
    require(vkAllocateMemory(device, &alloc_info, nullptr, &memory) == VK_SUCCESS, "Failed to allocate Vulkan buffer memory");
    vkBindBufferMemory(device, buffer, memory, 0);
}

VkCommandBuffer begin_one_time_commands(VkDevice device, VkCommandPool command_pool) {
    VkCommandBufferAllocateInfo alloc_info {};
    alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    alloc_info.commandPool = command_pool;
    alloc_info.commandBufferCount = 1;

    VkCommandBuffer command_buffer = VK_NULL_HANDLE;
    require(vkAllocateCommandBuffers(device, &alloc_info, &command_buffer) == VK_SUCCESS, "Failed to allocate one-time command buffer");
    VkCommandBufferBeginInfo begin_info {};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    require(vkBeginCommandBuffer(command_buffer, &begin_info) == VK_SUCCESS, "Failed to begin one-time command buffer");
    return command_buffer;
}

void end_one_time_commands(VkDevice device, VkQueue queue, VkCommandPool command_pool, VkCommandBuffer command_buffer) {
    require(vkEndCommandBuffer(command_buffer) == VK_SUCCESS, "Failed to end one-time command buffer");
    VkSubmitInfo submit_info {};
    submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit_info.commandBufferCount = 1;
    submit_info.pCommandBuffers = &command_buffer;
    require(vkQueueSubmit(queue, 1, &submit_info, VK_NULL_HANDLE) == VK_SUCCESS, "Failed to submit one-time command buffer");
    vkQueueWaitIdle(queue);
    vkFreeCommandBuffers(device, command_pool, 1, &command_buffer);
}

void transition_image_layout(VkDevice device, VkQueue queue, VkCommandPool command_pool, VkImage image, VkImageLayout old_layout, VkImageLayout new_layout) {
    const auto command_buffer = begin_one_time_commands(device, command_pool);
    VkImageMemoryBarrier barrier {};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout = old_layout;
    barrier.newLayout = new_layout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.baseMipLevel = 0;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount = 1;

    VkPipelineStageFlags source_stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    VkPipelineStageFlags destination_stage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    if (old_layout == VK_IMAGE_LAYOUT_UNDEFINED && new_layout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL) {
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        destination_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    } else if (old_layout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL && new_layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        source_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    }

    vkCmdPipelineBarrier(command_buffer, source_stage, destination_stage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    end_one_time_commands(device, queue, command_pool, command_buffer);
}

void copy_buffer_to_image(VkDevice device, VkQueue queue, VkCommandPool command_pool, VkBuffer buffer, VkImage image, std::uint32_t width, std::uint32_t height) {
    const auto command_buffer = begin_one_time_commands(device, command_pool);
    VkBufferImageCopy region {};
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.mipLevel = 0;
    region.imageSubresource.baseArrayLayer = 0;
    region.imageSubresource.layerCount = 1;
    region.imageExtent = {width, height, 1};
    vkCmdCopyBufferToImage(command_buffer, buffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    end_one_time_commands(device, queue, command_pool, command_buffer);
}

std::array<float, 2> to_ndc(Vec2 point, Rect viewport) {
    return {
        (point.x / viewport.width) * 2.0f - 1.0f,
        (point.y / viewport.height) * 2.0f - 1.0f,
    };
}

void append_quad_vertices(std::vector<Vertex>& vertices, Rect rect, Rect uv, Color color, Rect viewport) {
    if (viewport.width <= 0.0f || viewport.height <= 0.0f || rect.width <= 0.0f || rect.height <= 0.0f) {
        return;
    }

    const auto x0 = rect.x;
    const auto y0 = rect.y;
    const auto x1 = rect.right();
    const auto y1 = rect.bottom();

    const auto p0 = to_ndc({x0, y0}, viewport);
    const auto p1 = to_ndc({x1, y0}, viewport);
    const auto p2 = to_ndc({x1, y1}, viewport);
    const auto p3 = to_ndc({x0, y1}, viewport);
    const float u0 = uv.x;
    const float v0 = uv.y;
    const float u1 = uv.x + uv.width;
    const float v1 = uv.y + uv.height;
    vertices.push_back({p0[0], p0[1], color.r, color.g, color.b, color.a, u0, v0});
    vertices.push_back({p1[0], p1[1], color.r, color.g, color.b, color.a, u1, v0});
    vertices.push_back({p2[0], p2[1], color.r, color.g, color.b, color.a, u1, v1});
    vertices.push_back({p2[0], p2[1], color.r, color.g, color.b, color.a, u1, v1});
    vertices.push_back({p3[0], p3[1], color.r, color.g, color.b, color.a, u0, v1});
    vertices.push_back({p0[0], p0[1], color.r, color.g, color.b, color.a, u0, v0});
}

Rect white_pixel_uv(std::uint32_t texture_width, std::uint32_t texture_height) {
    return {
        (static_cast<float>(white_texture_pixel_x) + 0.5f) / static_cast<float>(std::max<std::uint32_t>(1u, texture_width)),
        (static_cast<float>(white_texture_pixel_y) + 0.5f) / static_cast<float>(std::max<std::uint32_t>(1u, texture_height)),
        0.0f,
        0.0f,
    };
}

void append_rect_vertices(std::vector<Vertex>& vertices, Rect rect, Color color, Rect viewport, std::uint32_t texture_width, std::uint32_t texture_height) {
    append_quad_vertices(vertices, rect, white_pixel_uv(texture_width, texture_height), color, viewport);
}

void append_sdf_rect_vertices(std::vector<Vertex>& vertices, Rect rect, Color color, float radius, Rect viewport, std::uint32_t texture_width, std::uint32_t texture_height) {
    const float r = std::clamp(radius, 0.0f, std::min(rect.width, rect.height) * 0.5f);
    if (r <= 0.0f) {
        append_rect_vertices(vertices, rect, color, viewport, texture_width, texture_height);
        return;
    }

    const auto x0 = rect.x;
    const auto y0 = rect.y;
    const auto x1 = rect.right();
    const auto y1 = rect.bottom();
    const auto p0 = to_ndc({x0, y0}, viewport);
    const auto p1 = to_ndc({x1, y0}, viewport);
    const auto p2 = to_ndc({x1, y1}, viewport);
    const auto p3 = to_ndc({x0, y1}, viewport);
    const auto uv = white_pixel_uv(texture_width, texture_height);
    const auto make = [&](const std::array<float, 2>& point, float local_x, float local_y) {
        return Vertex {point[0], point[1], color.r, color.g, color.b, color.a, uv.x, uv.y, local_x, local_y, rect.width, rect.height, r, 1.0f};
    };
    vertices.push_back(make(p0, 0.0f, 0.0f));
    vertices.push_back(make(p1, rect.width, 0.0f));
    vertices.push_back(make(p2, rect.width, rect.height));
    vertices.push_back(make(p2, rect.width, rect.height));
    vertices.push_back(make(p3, 0.0f, rect.height));
    vertices.push_back(make(p0, 0.0f, 0.0f));
}

void append_utf8(std::string& text, char32_t codepoint) {
    if (codepoint <= 0x7F) {
        text.push_back(static_cast<char>(codepoint));
    } else if (codepoint <= 0x7FF) {
        text.push_back(static_cast<char>(0xC0u | ((codepoint >> 6u) & 0x1Fu)));
        text.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
    } else if (codepoint <= 0xFFFF) {
        text.push_back(static_cast<char>(0xE0u | ((codepoint >> 12u) & 0x0Fu)));
        text.push_back(static_cast<char>(0x80u | ((codepoint >> 6u) & 0x3Fu)));
        text.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
    } else if (codepoint <= 0x10FFFF) {
        text.push_back(static_cast<char>(0xF0u | ((codepoint >> 18u) & 0x07u)));
        text.push_back(static_cast<char>(0x80u | ((codepoint >> 12u) & 0x3Fu)));
        text.push_back(static_cast<char>(0x80u | ((codepoint >> 6u) & 0x3Fu)));
        text.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
    }
}

BackendTextResources build_backend_text_resources() {
    BackendTextResources resources;
    const std::array<const char*, 4> font_candidates {
        "/usr/share/fonts/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
    };

    bool loaded_real_font = false;
    for (const char* path : font_candidates) {
        const auto loaded = resources.book.load({path, FontRole::ui, 14.0f, {}});
        if (loaded.ok) {
            loaded_real_font = true;
            break;
        }
    }
    if (!loaded_real_font) {
        const auto loaded = resources.book.add_memory({"zgui-backend-text-placeholder", FontRole::ui, 14.0f, {}}, {std::byte {1}});
        if (!loaded.ok) {
            return resources;
        }
    }

    std::string atlas_text;
    atlas_text.reserve(160 + (0x04FFu - 0x0400u + 1u) * 2u);
    for (int ch = 32; ch <= 126; ++ch) {
        atlas_text.push_back(static_cast<char>(ch));
    }
    for (char32_t codepoint = 0x0400; codepoint <= 0x04FF; ++codepoint) {
        append_utf8(atlas_text, codepoint);
    }
    atlas_text += " office efficient affine fi fl ffi Привет интерфейс";
    const auto shaped = shape_text(resources.book, atlas_text);
    auto glyphs = shaped_glyph_keys(shaped.glyphs);
    const auto run = build_glyph_run(resources.book.fallback_chain(), atlas_text);
    for (const auto glyph : unique_glyphs(run)) {
        if (std::find(glyphs.begin(), glyphs.end(), glyph) == glyphs.end()) {
            glyphs.push_back(glyph);
        }
    }
    resources.atlas = build_font_atlas(resources.book, glyphs, {.width = 1024, .height = 512, .padding = 1});
    if (resources.atlas.entries.empty()) {
        resources.atlas = build_font_atlas(resources.book, unique_glyphs(run), {.width = 1024, .height = 512, .padding = 1});
    }
    return resources;
}

std::vector<GlyphRunItem> build_backend_glyph_run(std::string_view text) {
    std::vector<GlyphRunItem> run;
    for (const auto& decoded : decode_utf8(text)) {
        run.push_back({
            .glyph = GlyphKey {
                .font_index = 0u,
                .codepoint = decoded.valid ? decoded.codepoint : U'?',
            },
            .byte_offset = decoded.offset,
            .byte_length = decoded.length,
            .missing = false,
        });
    }
    return run;
}

std::vector<std::uint32_t> font_atlas_rgba(const FontAtlas& atlas) {
    std::vector<std::uint32_t> rgba(static_cast<std::size_t>(atlas.config.width) * atlas.config.height, 0x00000000u);
    const auto count = std::min(rgba.size(), atlas.pixels.size());
    for (std::size_t index = 0; index < count; ++index) {
        const auto alpha = static_cast<std::uint32_t>(std::to_integer<unsigned char>(atlas.pixels[index]));
        rgba[index] = (alpha << 24u) | 0x00FFFFFFu;
    }
    if (!rgba.empty()) {
        rgba[static_cast<std::size_t>(white_texture_pixel_y) * atlas.config.width + white_texture_pixel_x] = 0xFFFFFFFFu;
    }
    return rgba;
}

VkRect2D to_vk_scissor(Rect clip, Rect viewport) {
    const float x0 = std::clamp(clip.x, 0.0f, viewport.width);
    const float y0 = std::clamp(clip.y, 0.0f, viewport.height);
    const float x1 = std::clamp(clip.right(), x0, viewport.width);
    const float y1 = std::clamp(clip.bottom(), y0, viewport.height);
    return {
        {
            static_cast<std::int32_t>(std::floor(x0)),
            static_cast<std::int32_t>(std::floor(y0)),
        },
        {
            static_cast<std::uint32_t>(std::ceil(x1) - std::floor(x0)),
            static_cast<std::uint32_t>(std::ceil(y1) - std::floor(y0)),
        },
    };
}

void append_text_vertices(std::vector<Vertex>& vertices, const DrawCommand& command, Rect viewport, const BackendTextResources& text) {
    const float max_x = command.bounds.width > 0.0f ? command.bounds.x + command.bounds.width : std::numeric_limits<float>::max();
    std::vector<GlyphQuad> quads;
    if (text.book.font_count() > 0u) {
        auto shaped = shape_text(text.book, command.text);
        if (command.bounds.width > 0.0f) {
            const auto fitted = ellipsize_shaped_text(shaped.glyphs, command.text, command.bounds.width);
            if (fitted != command.text) {
                shaped = shape_text(text.book, fitted);
            }
        }
        quads = layout_shaped_glyph_quads(text.atlas, shaped.glyphs, {command.bounds.x, command.bounds.y}, backend_text_line_height);
        if (!shaped.glyphs.empty() && quads.empty()) {
            quads.clear();
        }
    }
    if (quads.empty()) {
        const auto run = build_backend_glyph_run(command.text);
        quads = layout_glyph_quads(text.atlas, run, {command.bounds.x, command.bounds.y}, backend_text_line_height);
    }
    for (const auto& quad : quads) {
        if (quad.bounds.right() <= max_x) {
            append_quad_vertices(vertices, quad.bounds, quad.uv, command.color, viewport);
        }
    }
}

PreparedDrawData prepare_draw_data(const DrawList& draw_list, Rect viewport, const BackendTextResources& text, std::uint32_t texture_width, std::uint32_t texture_height) {
    PreparedDrawData prepared;
    if (viewport.width <= 0.0f || viewport.height <= 0.0f) {
        return prepared;
    }

    const Rect viewport_clip {0.0f, 0.0f, viewport.width, viewport.height};
    std::vector<Rect> clip_stack {viewport_clip};
    auto begin_batch = [&](std::uint32_t texture_id) {
        if (prepared.batches.empty() || prepared.batches.back().vertex_count > 0u || prepared.batches.back().clip.x != clip_stack.back().x
            || prepared.batches.back().clip.y != clip_stack.back().y || prepared.batches.back().clip.width != clip_stack.back().width
            || prepared.batches.back().clip.height != clip_stack.back().height || prepared.batches.back().texture_id != texture_id) {
            prepared.batches.push_back({
                .clip = clip_stack.back(),
                .texture_id = texture_id,
                .first_vertex = static_cast<std::uint32_t>(prepared.vertices.size()),
                .vertex_count = 0,
            });
        }
        return prepared.batches.back().first_vertex + prepared.batches.back().vertex_count;
    };
    auto finish_batch = [&](std::uint32_t before) {
        prepared.batches.back().vertex_count += static_cast<std::uint32_t>(prepared.vertices.size()) - before;
    };

    for (const auto& command : draw_list.commands()) {
        if (command.kind == DrawCommand::Kind::rect) {
            const auto before = begin_batch(0);
            append_sdf_rect_vertices(prepared.vertices, command.bounds, command.color, command.radius, viewport, texture_width, texture_height);
            finish_batch(before);
        } else if (command.kind == DrawCommand::Kind::image) {
            const auto before = begin_batch(command.texture_id);
            append_quad_vertices(prepared.vertices, command.bounds, command.uv, command.color, viewport);
            finish_batch(before);
        } else if (command.kind == DrawCommand::Kind::text) {
            const auto before = begin_batch(0);
            append_text_vertices(prepared.vertices, command, viewport, text);
            finish_batch(before);
        } else if (command.kind == DrawCommand::Kind::clip_push) {
            clip_stack.push_back(intersect_rect(command.bounds, clip_stack.back()).value_or(Rect {}));
        } else if (command.kind == DrawCommand::Kind::clip_pop) {
            if (clip_stack.size() > 1u) {
                clip_stack.pop_back();
            }
        }
    }
    prepared.batches.erase(
        std::remove_if(prepared.batches.begin(), prepared.batches.end(), [](const DrawBatch& batch) {
            return batch.vertex_count == 0u || batch.clip.width <= 0.0f || batch.clip.height <= 0.0f;
        }),
        prepared.batches.end());
    return prepared;
}

} // namespace

struct VulkanGlfwBackend::Impl {
    GLFWwindow* window = nullptr;
    GLFWcursor* arrow_cursor = nullptr;
    GLFWcursor* hand_cursor = nullptr;
    GLFWcursor* h_resize_cursor = nullptr;
    GLFWcursor* v_resize_cursor = nullptr;
    VkInstance instance = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkPhysicalDevice physical_device = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue graphics_queue = VK_NULL_HANDLE;
    VkQueue present_queue = VK_NULL_HANDLE;
    QueueFamilyIndices queues;

    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkFormat swapchain_format = VK_FORMAT_UNDEFINED;
    VkExtent2D swapchain_extent {};
    std::vector<VkImage> swapchain_images;
    std::vector<VkImageView> swapchain_image_views;
    std::vector<VkFramebuffer> framebuffers;

    VkRenderPass render_pass = VK_NULL_HANDLE;
    VkDescriptorSetLayout descriptor_set_layout = VK_NULL_HANDLE;
    VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
    VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkCommandPool command_pool = VK_NULL_HANDLE;
    std::vector<VkCommandBuffer> command_buffers;

    VkBuffer vertex_buffer = VK_NULL_HANDLE;
    VkDeviceMemory vertex_memory = VK_NULL_HANDLE;
    std::size_t vertex_capacity = 0;

    VkSampler sampler = VK_NULL_HANDLE;
    std::vector<TextureSlot> texture_slots;
    BackendTextResources backend_text;

    VkSemaphore image_available = VK_NULL_HANDLE;
    VkSemaphore render_finished = VK_NULL_HANDLE;
    VkFence in_flight = VK_NULL_HANDLE;

    InputSnapshot input {};
    bool framebuffer_resized = false;
    bool vsync = true;
    CursorKind cursor = CursorKind::arrow;

    void create_device_resources();
    void cleanup_device_resources();
    void create_swapchain_resources();
    void cleanup_swapchain_resources();
    void recreate_swapchain();
    void ensure_vertex_buffer(std::size_t vertex_count);
    void create_texture_resources();
    void cleanup_texture_resources();
    void destroy_texture_slot(TextureSlot& slot);
    void allocate_texture_descriptor(TextureSlot& slot);
    void upload_texture_rgba(TextureSlot& slot, std::span<const std::uint32_t> pixels, std::uint32_t width, std::uint32_t height);
    void update_descriptor_image(TextureSlot& slot);
    [[nodiscard]] const TextureSlot& texture_slot(std::uint32_t texture_id) const noexcept;
};

void VulkanGlfwBackend::Impl::create_device_resources() {
    std::uint32_t device_count = 0;
    vkEnumeratePhysicalDevices(instance, &device_count, nullptr);
    require(device_count > 0, "No Vulkan physical devices available");
    std::vector<VkPhysicalDevice> devices(device_count);
    vkEnumeratePhysicalDevices(instance, &device_count, devices.data());

    for (const auto candidate : devices) {
        const auto candidate_queues = find_queue_families(candidate, surface);
        const auto support = query_swapchain_support(candidate, surface);
        if (candidate_queues.complete() && device_supports_swapchain(candidate) && !support.formats.empty() && !support.present_modes.empty()) {
            physical_device = candidate;
            queues = candidate_queues;
            break;
        }
    }
    require(physical_device != VK_NULL_HANDLE, "Failed to find a Vulkan device with graphics, present, and swapchain support");

    const std::array<std::uint32_t, 2> queue_indices {queues.graphics.value(), queues.present.value()};
    std::vector<VkDeviceQueueCreateInfo> queue_infos;
    float priority = 1.0f;
    for (std::uint32_t queue_index : queue_indices) {
        if (std::any_of(queue_infos.begin(), queue_infos.end(), [&](const VkDeviceQueueCreateInfo& info) {
                return info.queueFamilyIndex == queue_index;
            })) {
            continue;
        }
        VkDeviceQueueCreateInfo queue_info {};
        queue_info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        queue_info.queueFamilyIndex = queue_index;
        queue_info.queueCount = 1;
        queue_info.pQueuePriorities = &priority;
        queue_infos.push_back(queue_info);
    }

    const char* extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    VkPhysicalDeviceFeatures features {};
    VkDeviceCreateInfo create_info {};
    create_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    create_info.queueCreateInfoCount = static_cast<std::uint32_t>(queue_infos.size());
    create_info.pQueueCreateInfos = queue_infos.data();
    create_info.enabledExtensionCount = 1;
    create_info.ppEnabledExtensionNames = extensions;
    create_info.pEnabledFeatures = &features;
    require(vkCreateDevice(physical_device, &create_info, nullptr, &device) == VK_SUCCESS, "Failed to create Vulkan logical device");

    vkGetDeviceQueue(device, queues.graphics.value(), 0, &graphics_queue);
    vkGetDeviceQueue(device, queues.present.value(), 0, &present_queue);

    VkCommandPoolCreateInfo pool_info {};
    pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool_info.queueFamilyIndex = queues.graphics.value();
    require(vkCreateCommandPool(device, &pool_info, nullptr, &command_pool) == VK_SUCCESS, "Failed to create Vulkan command pool");

    create_texture_resources();

    VkSemaphoreCreateInfo semaphore_info {};
    semaphore_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    require(vkCreateSemaphore(device, &semaphore_info, nullptr, &image_available) == VK_SUCCESS, "Failed to create image-available semaphore");
    require(vkCreateSemaphore(device, &semaphore_info, nullptr, &render_finished) == VK_SUCCESS, "Failed to create render-finished semaphore");

    VkFenceCreateInfo fence_info {};
    fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fence_info.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    require(vkCreateFence(device, &fence_info, nullptr, &in_flight) == VK_SUCCESS, "Failed to create frame fence");
}

void VulkanGlfwBackend::Impl::cleanup_device_resources() {
    if (device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(device);
        cleanup_swapchain_resources();
        cleanup_texture_resources();
        if (vertex_buffer != VK_NULL_HANDLE) {
            vkDestroyBuffer(device, vertex_buffer, nullptr);
        }
        if (vertex_memory != VK_NULL_HANDLE) {
            vkFreeMemory(device, vertex_memory, nullptr);
        }
        if (in_flight != VK_NULL_HANDLE) {
            vkDestroyFence(device, in_flight, nullptr);
        }
        if (render_finished != VK_NULL_HANDLE) {
            vkDestroySemaphore(device, render_finished, nullptr);
        }
        if (image_available != VK_NULL_HANDLE) {
            vkDestroySemaphore(device, image_available, nullptr);
        }
        if (command_pool != VK_NULL_HANDLE) {
            vkDestroyCommandPool(device, command_pool, nullptr);
        }
        vkDestroyDevice(device, nullptr);
    }
}

void VulkanGlfwBackend::Impl::create_texture_resources() {
    VkSamplerCreateInfo sampler_info {};
    sampler_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler_info.magFilter = VK_FILTER_NEAREST;
    sampler_info.minFilter = VK_FILTER_NEAREST;
    sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_info.maxAnisotropy = 1.0f;
    sampler_info.borderColor = VK_BORDER_COLOR_INT_OPAQUE_WHITE;
    sampler_info.unnormalizedCoordinates = VK_FALSE;
    require(vkCreateSampler(device, &sampler_info, nullptr, &sampler) == VK_SUCCESS, "Failed to create texture sampler");

    VkDescriptorSetLayoutBinding sampler_binding {};
    sampler_binding.binding = 0;
    sampler_binding.descriptorCount = 1;
    sampler_binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    sampler_binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo layout_info {};
    layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout_info.bindingCount = 1;
    layout_info.pBindings = &sampler_binding;
    require(vkCreateDescriptorSetLayout(device, &layout_info, nullptr, &descriptor_set_layout) == VK_SUCCESS, "Failed to create descriptor set layout");

    VkDescriptorPoolSize pool_size {};
    pool_size.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    pool_size.descriptorCount = max_texture_slots;
    VkDescriptorPoolCreateInfo pool_info {};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &pool_size;
    pool_info.maxSets = max_texture_slots;
    require(vkCreateDescriptorPool(device, &pool_info, nullptr, &descriptor_pool) == VK_SUCCESS, "Failed to create descriptor pool");

    backend_text = build_backend_text_resources();
    require(!backend_text.atlas.pixels.empty(), "Failed to build backend text atlas");
    texture_slots.resize(1);
    upload_texture_rgba(texture_slots.front(), font_atlas_rgba(backend_text.atlas), backend_text.atlas.config.width, backend_text.atlas.config.height);
    allocate_texture_descriptor(texture_slots.front());
    update_descriptor_image(texture_slots.front());
}

void VulkanGlfwBackend::Impl::destroy_texture_slot(TextureSlot& slot) {
    if (slot.view != VK_NULL_HANDLE) {
        vkDestroyImageView(device, slot.view, nullptr);
        slot.view = VK_NULL_HANDLE;
    }
    if (slot.image != VK_NULL_HANDLE) {
        vkDestroyImage(device, slot.image, nullptr);
        slot.image = VK_NULL_HANDLE;
    }
    if (slot.memory != VK_NULL_HANDLE) {
        vkFreeMemory(device, slot.memory, nullptr);
        slot.memory = VK_NULL_HANDLE;
    }
    slot.descriptor_set = VK_NULL_HANDLE;
    slot.width = 1;
    slot.height = 1;
}

void VulkanGlfwBackend::Impl::allocate_texture_descriptor(TextureSlot& slot) {
    VkDescriptorSetAllocateInfo descriptor_alloc {};
    descriptor_alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    descriptor_alloc.descriptorPool = descriptor_pool;
    descriptor_alloc.descriptorSetCount = 1;
    descriptor_alloc.pSetLayouts = &descriptor_set_layout;
    require(vkAllocateDescriptorSets(device, &descriptor_alloc, &slot.descriptor_set) == VK_SUCCESS, "Failed to allocate texture descriptor set");
}

void VulkanGlfwBackend::Impl::upload_texture_rgba(TextureSlot& slot, std::span<const std::uint32_t> pixels, std::uint32_t width, std::uint32_t height) {
    require(!pixels.empty() && width > 0 && height > 0, "Cannot upload an empty texture");
    const auto previous_descriptor = slot.descriptor_set;
    destroy_texture_slot(slot);
    slot.descriptor_set = previous_descriptor;

    const VkDeviceSize atlas_size = sizeof(std::uint32_t) * pixels.size();
    VkBuffer staging_buffer = VK_NULL_HANDLE;
    VkDeviceMemory staging_memory = VK_NULL_HANDLE;
    create_buffer(
        physical_device,
        device,
        atlas_size,
        VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
        staging_buffer,
        staging_memory);

    void* mapped = nullptr;
    vkMapMemory(device, staging_memory, 0, atlas_size, 0, &mapped);
    std::memcpy(mapped, pixels.data(), static_cast<std::size_t>(atlas_size));
    vkUnmapMemory(device, staging_memory);

    VkImageCreateInfo image_info {};
    image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image_info.imageType = VK_IMAGE_TYPE_2D;
    image_info.extent = {width, height, 1};
    image_info.mipLevels = 1;
    image_info.arrayLayers = 1;
    image_info.format = VK_FORMAT_R8G8B8A8_UNORM;
    image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
    image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    image_info.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    image_info.samples = VK_SAMPLE_COUNT_1_BIT;
    image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    require(vkCreateImage(device, &image_info, nullptr, &slot.image) == VK_SUCCESS, "Failed to create atlas texture image");

    VkMemoryRequirements requirements {};
    vkGetImageMemoryRequirements(device, slot.image, &requirements);
    VkMemoryAllocateInfo alloc_info {};
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = requirements.size;
    alloc_info.memoryTypeIndex = find_memory_type(physical_device, requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    require(vkAllocateMemory(device, &alloc_info, nullptr, &slot.memory) == VK_SUCCESS, "Failed to allocate atlas texture memory");
    vkBindImageMemory(device, slot.image, slot.memory, 0);

    transition_image_layout(device, graphics_queue, command_pool, slot.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    copy_buffer_to_image(device, graphics_queue, command_pool, staging_buffer, slot.image, width, height);
    transition_image_layout(device, graphics_queue, command_pool, slot.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    vkDestroyBuffer(device, staging_buffer, nullptr);
    vkFreeMemory(device, staging_memory, nullptr);

    VkImageViewCreateInfo view_info {};
    view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image = slot.image;
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view_info.format = VK_FORMAT_R8G8B8A8_UNORM;
    view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    view_info.subresourceRange.baseMipLevel = 0;
    view_info.subresourceRange.levelCount = 1;
    view_info.subresourceRange.baseArrayLayer = 0;
    view_info.subresourceRange.layerCount = 1;
    require(vkCreateImageView(device, &view_info, nullptr, &slot.view) == VK_SUCCESS, "Failed to create atlas texture image view");
    slot.width = width;
    slot.height = height;
}

void VulkanGlfwBackend::Impl::update_descriptor_image(TextureSlot& slot) {
    if (slot.descriptor_set == VK_NULL_HANDLE || slot.view == VK_NULL_HANDLE || sampler == VK_NULL_HANDLE) {
        return;
    }
    VkDescriptorImageInfo image_descriptor {};
    image_descriptor.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    image_descriptor.imageView = slot.view;
    image_descriptor.sampler = sampler;
    VkWriteDescriptorSet write {};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = slot.descriptor_set;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image_descriptor;
    vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
}

const TextureSlot& VulkanGlfwBackend::Impl::texture_slot(std::uint32_t texture_id) const noexcept {
    if (texture_id < texture_slots.size() && texture_slots[texture_id].descriptor_set != VK_NULL_HANDLE) {
        return texture_slots[texture_id];
    }
    return texture_slots.front();
}

void VulkanGlfwBackend::Impl::cleanup_texture_resources() {
    for (auto& slot : texture_slots) {
        destroy_texture_slot(slot);
    }
    texture_slots.clear();
    if (descriptor_pool != VK_NULL_HANDLE) {
        vkDestroyDescriptorPool(device, descriptor_pool, nullptr);
        descriptor_pool = VK_NULL_HANDLE;
    }
    if (descriptor_set_layout != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(device, descriptor_set_layout, nullptr);
        descriptor_set_layout = VK_NULL_HANDLE;
    }
    if (sampler != VK_NULL_HANDLE) {
        vkDestroySampler(device, sampler, nullptr);
        sampler = VK_NULL_HANDLE;
    }
}

void VulkanGlfwBackend::Impl::create_swapchain_resources() {
    const auto support = query_swapchain_support(physical_device, surface);
    const auto surface_format = choose_surface_format(support.formats);
    const auto present_mode = choose_present_mode(support.present_modes, vsync);
    const auto extent = choose_extent(support.capabilities, window);
    if (extent.width == 0 || extent.height == 0) {
        return;
    }

    std::uint32_t image_count = support.capabilities.minImageCount + 1;
    if (support.capabilities.maxImageCount > 0) {
        image_count = std::min(image_count, support.capabilities.maxImageCount);
    }

    VkSwapchainCreateInfoKHR create_info {};
    create_info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    create_info.surface = surface;
    create_info.minImageCount = image_count;
    create_info.imageFormat = surface_format.format;
    create_info.imageColorSpace = surface_format.colorSpace;
    create_info.imageExtent = extent;
    create_info.imageArrayLayers = 1;
    create_info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;

    const std::array<std::uint32_t, 2> queue_indices {queues.graphics.value(), queues.present.value()};
    if (queues.graphics != queues.present) {
        create_info.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        create_info.queueFamilyIndexCount = static_cast<std::uint32_t>(queue_indices.size());
        create_info.pQueueFamilyIndices = queue_indices.data();
    } else {
        create_info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    }
    create_info.preTransform = support.capabilities.currentTransform;
    create_info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    create_info.presentMode = present_mode;
    create_info.clipped = VK_TRUE;
    create_info.oldSwapchain = VK_NULL_HANDLE;

    require(vkCreateSwapchainKHR(device, &create_info, nullptr, &swapchain) == VK_SUCCESS, "Failed to create Vulkan swapchain");
    vkGetSwapchainImagesKHR(device, swapchain, &image_count, nullptr);
    swapchain_images.resize(image_count);
    vkGetSwapchainImagesKHR(device, swapchain, &image_count, swapchain_images.data());
    swapchain_format = surface_format.format;
    swapchain_extent = extent;

    swapchain_image_views.resize(swapchain_images.size());
    for (std::size_t i = 0; i < swapchain_images.size(); ++i) {
        VkImageViewCreateInfo view_info {};
        view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view_info.image = swapchain_images[i];
        view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view_info.format = swapchain_format;
        view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        view_info.subresourceRange.baseMipLevel = 0;
        view_info.subresourceRange.levelCount = 1;
        view_info.subresourceRange.baseArrayLayer = 0;
        view_info.subresourceRange.layerCount = 1;
        require(vkCreateImageView(device, &view_info, nullptr, &swapchain_image_views[i]) == VK_SUCCESS, "Failed to create swapchain image view");
    }

    VkAttachmentDescription color_attachment {};
    color_attachment.format = swapchain_format;
    color_attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    color_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color_attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color_attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color_attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    color_attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    color_attachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

    VkAttachmentReference color_ref {};
    color_ref.attachment = 0;
    color_ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass {};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color_ref;

    VkSubpassDependency dependency {};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo render_pass_info {};
    render_pass_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    render_pass_info.attachmentCount = 1;
    render_pass_info.pAttachments = &color_attachment;
    render_pass_info.subpassCount = 1;
    render_pass_info.pSubpasses = &subpass;
    render_pass_info.dependencyCount = 1;
    render_pass_info.pDependencies = &dependency;
    require(vkCreateRenderPass(device, &render_pass_info, nullptr, &render_pass) == VK_SUCCESS, "Failed to create render pass");

    const auto vert = read_file(std::string(ZGUI_SHADER_DIR) + "/solid.vert.spv");
    const auto frag = read_file(std::string(ZGUI_SHADER_DIR) + "/solid.frag.spv");
    VkShaderModuleCreateInfo vert_info {};
    vert_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    vert_info.codeSize = vert.size();
    vert_info.pCode = reinterpret_cast<const std::uint32_t*>(vert.data());
    VkShaderModuleCreateInfo frag_info {};
    frag_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    frag_info.codeSize = frag.size();
    frag_info.pCode = reinterpret_cast<const std::uint32_t*>(frag.data());
    VkShaderModule vert_module = VK_NULL_HANDLE;
    VkShaderModule frag_module = VK_NULL_HANDLE;
    require(vkCreateShaderModule(device, &vert_info, nullptr, &vert_module) == VK_SUCCESS, "Failed to create vertex shader module");
    require(vkCreateShaderModule(device, &frag_info, nullptr, &frag_module) == VK_SUCCESS, "Failed to create fragment shader module");

    VkPipelineShaderStageCreateInfo stages[2] {};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vert_module;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = frag_module;
    stages[1].pName = "main";

    VkVertexInputBindingDescription binding {};
    binding.binding = 0;
    binding.stride = sizeof(Vertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    std::array<VkVertexInputAttributeDescription, 7> attributes {};
    attributes[0].binding = 0;
    attributes[0].location = 0;
    attributes[0].format = VK_FORMAT_R32G32_SFLOAT;
    attributes[0].offset = offsetof(Vertex, x);
    attributes[1].binding = 0;
    attributes[1].location = 1;
    attributes[1].format = VK_FORMAT_R32G32B32A32_SFLOAT;
    attributes[1].offset = offsetof(Vertex, r);
    attributes[2].binding = 0;
    attributes[2].location = 2;
    attributes[2].format = VK_FORMAT_R32G32_SFLOAT;
    attributes[2].offset = offsetof(Vertex, u);
    attributes[3].binding = 0;
    attributes[3].location = 3;
    attributes[3].format = VK_FORMAT_R32G32_SFLOAT;
    attributes[3].offset = offsetof(Vertex, local_x);
    attributes[4].binding = 0;
    attributes[4].location = 4;
    attributes[4].format = VK_FORMAT_R32G32_SFLOAT;
    attributes[4].offset = offsetof(Vertex, rect_width);
    attributes[5].binding = 0;
    attributes[5].location = 5;
    attributes[5].format = VK_FORMAT_R32_SFLOAT;
    attributes[5].offset = offsetof(Vertex, radius);
    attributes[6].binding = 0;
    attributes[6].location = 6;
    attributes[6].format = VK_FORMAT_R32_SFLOAT;
    attributes[6].offset = offsetof(Vertex, mode);

    VkPipelineVertexInputStateCreateInfo vertex_input {};
    vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertex_input.vertexBindingDescriptionCount = 1;
    vertex_input.pVertexBindingDescriptions = &binding;
    vertex_input.vertexAttributeDescriptionCount = static_cast<std::uint32_t>(attributes.size());
    vertex_input.pVertexAttributeDescriptions = attributes.data();

    VkPipelineInputAssemblyStateCreateInfo input_assembly {};
    input_assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkViewport viewport {};
    viewport.width = static_cast<float>(swapchain_extent.width);
    viewport.height = static_cast<float>(swapchain_extent.height);
    viewport.maxDepth = 1.0f;
    VkRect2D scissor {{0, 0}, swapchain_extent};
    VkPipelineViewportStateCreateInfo viewport_state {};
    viewport_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport_state.viewportCount = 1;
    viewport_state.pViewports = &viewport;
    viewport_state.scissorCount = 1;
    viewport_state.pScissors = &scissor;

    const std::array<VkDynamicState, 1> dynamic_states {VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic_state {};
    dynamic_state.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic_state.dynamicStateCount = static_cast<std::uint32_t>(dynamic_states.size());
    dynamic_state.pDynamicStates = dynamic_states.data();

    VkPipelineRasterizationStateCreateInfo rasterizer {};
    rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
    rasterizer.cullMode = VK_CULL_MODE_NONE;
    rasterizer.frontFace = VK_FRONT_FACE_CLOCKWISE;
    rasterizer.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisampling {};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineColorBlendAttachmentState blend_attachment {};
    blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    blend_attachment.blendEnable = VK_TRUE;
    blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend_attachment.colorBlendOp = VK_BLEND_OP_ADD;
    blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend_attachment.alphaBlendOp = VK_BLEND_OP_ADD;

    VkPipelineColorBlendStateCreateInfo color_blending {};
    color_blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    color_blending.attachmentCount = 1;
    color_blending.pAttachments = &blend_attachment;

    VkPipelineLayoutCreateInfo pipeline_layout_info {};
    pipeline_layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipeline_layout_info.setLayoutCount = 1;
    pipeline_layout_info.pSetLayouts = &descriptor_set_layout;
    require(vkCreatePipelineLayout(device, &pipeline_layout_info, nullptr, &pipeline_layout) == VK_SUCCESS, "Failed to create pipeline layout");

    VkGraphicsPipelineCreateInfo pipeline_info {};
    pipeline_info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipeline_info.stageCount = 2;
    pipeline_info.pStages = stages;
    pipeline_info.pVertexInputState = &vertex_input;
    pipeline_info.pInputAssemblyState = &input_assembly;
    pipeline_info.pViewportState = &viewport_state;
    pipeline_info.pRasterizationState = &rasterizer;
    pipeline_info.pMultisampleState = &multisampling;
    pipeline_info.pColorBlendState = &color_blending;
    pipeline_info.pDynamicState = &dynamic_state;
    pipeline_info.layout = pipeline_layout;
    pipeline_info.renderPass = render_pass;
    require(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipeline_info, nullptr, &pipeline) == VK_SUCCESS, "Failed to create graphics pipeline");

    vkDestroyShaderModule(device, frag_module, nullptr);
    vkDestroyShaderModule(device, vert_module, nullptr);

    framebuffers.resize(swapchain_image_views.size());
    for (std::size_t i = 0; i < swapchain_image_views.size(); ++i) {
        VkImageView attachments[] = {swapchain_image_views[i]};
        VkFramebufferCreateInfo framebuffer_info {};
        framebuffer_info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        framebuffer_info.renderPass = render_pass;
        framebuffer_info.attachmentCount = 1;
        framebuffer_info.pAttachments = attachments;
        framebuffer_info.width = swapchain_extent.width;
        framebuffer_info.height = swapchain_extent.height;
        framebuffer_info.layers = 1;
        require(vkCreateFramebuffer(device, &framebuffer_info, nullptr, &framebuffers[i]) == VK_SUCCESS, "Failed to create framebuffer");
    }

    command_buffers.resize(framebuffers.size());
    VkCommandBufferAllocateInfo alloc_info {};
    alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    alloc_info.commandPool = command_pool;
    alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    alloc_info.commandBufferCount = static_cast<std::uint32_t>(command_buffers.size());
    require(vkAllocateCommandBuffers(device, &alloc_info, command_buffers.data()) == VK_SUCCESS, "Failed to allocate command buffers");
}

void VulkanGlfwBackend::Impl::cleanup_swapchain_resources() {
    if (device == VK_NULL_HANDLE) {
        return;
    }
    if (!command_buffers.empty()) {
        vkFreeCommandBuffers(device, command_pool, static_cast<std::uint32_t>(command_buffers.size()), command_buffers.data());
        command_buffers.clear();
    }
    for (auto framebuffer : framebuffers) {
        vkDestroyFramebuffer(device, framebuffer, nullptr);
    }
    framebuffers.clear();
    if (pipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(device, pipeline, nullptr);
        pipeline = VK_NULL_HANDLE;
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(device, pipeline_layout, nullptr);
        pipeline_layout = VK_NULL_HANDLE;
    }
    if (render_pass != VK_NULL_HANDLE) {
        vkDestroyRenderPass(device, render_pass, nullptr);
        render_pass = VK_NULL_HANDLE;
    }
    for (auto image_view : swapchain_image_views) {
        vkDestroyImageView(device, image_view, nullptr);
    }
    swapchain_image_views.clear();
    swapchain_images.clear();
    if (swapchain != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(device, swapchain, nullptr);
        swapchain = VK_NULL_HANDLE;
    }
}

void VulkanGlfwBackend::Impl::recreate_swapchain() {
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(window, &width, &height);
    if (width == 0 || height == 0) {
        return;
    }
    vkDeviceWaitIdle(device);
    cleanup_swapchain_resources();
    create_swapchain_resources();
    framebuffer_resized = false;
}

void VulkanGlfwBackend::Impl::ensure_vertex_buffer(std::size_t vertex_count) {
    if (vertex_count <= vertex_capacity) {
        return;
    }
    if (vertex_buffer != VK_NULL_HANDLE) {
        vkDestroyBuffer(device, vertex_buffer, nullptr);
        vertex_buffer = VK_NULL_HANDLE;
    }
    if (vertex_memory != VK_NULL_HANDLE) {
        vkFreeMemory(device, vertex_memory, nullptr);
        vertex_memory = VK_NULL_HANDLE;
    }

    vertex_capacity = std::max<std::size_t>(vertex_count, 1024);
    VkBufferCreateInfo buffer_info {};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizeof(Vertex) * vertex_capacity;
    buffer_info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    require(vkCreateBuffer(device, &buffer_info, nullptr, &vertex_buffer) == VK_SUCCESS, "Failed to create vertex buffer");

    VkMemoryRequirements requirements {};
    vkGetBufferMemoryRequirements(device, vertex_buffer, &requirements);
    VkMemoryAllocateInfo alloc_info {};
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = requirements.size;
    alloc_info.memoryTypeIndex = find_memory_type(physical_device, requirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    require(vkAllocateMemory(device, &alloc_info, nullptr, &vertex_memory) == VK_SUCCESS, "Failed to allocate vertex buffer memory");
    vkBindBufferMemory(device, vertex_buffer, vertex_memory, 0);
}

VulkanGlfwBackend::VulkanGlfwBackend(const BackendDesc& desc)
    : impl_(std::make_unique<Impl>()) {
    impl_->vsync = desc.vsync;
    configure_glfw_platform();
    require_glfw(glfwInit() == GLFW_TRUE, "Failed to initialize GLFW");
    require_glfw(glfwVulkanSupported() == GLFW_TRUE, "GLFW reports Vulkan is unavailable");

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, desc.resizable ? GLFW_TRUE : GLFW_FALSE);
    impl_->window = glfwCreateWindow(static_cast<int>(desc.width), static_cast<int>(desc.height), desc.title.c_str(), nullptr, nullptr);
    require_glfw(impl_->window != nullptr, "Failed to create GLFW window");
    impl_->arrow_cursor = glfwCreateStandardCursor(GLFW_ARROW_CURSOR);
    impl_->hand_cursor = glfwCreateStandardCursor(GLFW_HAND_CURSOR);
    impl_->h_resize_cursor = glfwCreateStandardCursor(GLFW_HRESIZE_CURSOR);
    impl_->v_resize_cursor = glfwCreateStandardCursor(GLFW_VRESIZE_CURSOR);

    std::uint32_t extension_count = 0;
    const char** extensions = glfwGetRequiredInstanceExtensions(&extension_count);
    require(extensions != nullptr && extension_count > 0, "GLFW did not provide Vulkan instance extensions");

    VkApplicationInfo app_info {};
    app_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app_info.pApplicationName = "zGUI";
    app_info.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
    app_info.pEngineName = "zGUI";
    app_info.engineVersion = VK_MAKE_VERSION(0, 1, 0);
    app_info.apiVersion = VK_API_VERSION_1_0;

    VkInstanceCreateInfo create_info {};
    create_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    create_info.pApplicationInfo = &app_info;
    create_info.enabledExtensionCount = extension_count;
    create_info.ppEnabledExtensionNames = extensions;
    require(vkCreateInstance(&create_info, nullptr, &impl_->instance) == VK_SUCCESS, "Failed to create Vulkan instance");
    require(glfwCreateWindowSurface(impl_->instance, impl_->window, nullptr, &impl_->surface) == VK_SUCCESS, "Failed to create Vulkan window surface");

    impl_->create_device_resources();
    impl_->create_swapchain_resources();

    glfwSetWindowUserPointer(impl_->window, impl_.get());
    glfwSetFramebufferSizeCallback(impl_->window, [](GLFWwindow* window, int, int) {
        auto* impl = static_cast<Impl*>(glfwGetWindowUserPointer(window));
        impl->framebuffer_resized = true;
    });
    glfwSetCursorPosCallback(impl_->window, [](GLFWwindow* window, double, double) {
        auto* impl = static_cast<Impl*>(glfwGetWindowUserPointer(window));
        impl->input.mouse_position = framebuffer_cursor_position(window);
    });
    glfwSetScrollCallback(impl_->window, [](GLFWwindow* window, double x, double y) {
        auto* impl = static_cast<Impl*>(glfwGetWindowUserPointer(window));
        impl->input.scroll_delta = {static_cast<float>(x), static_cast<float>(y)};
    });
    glfwSetCharCallback(impl_->window, [](GLFWwindow* window, unsigned int codepoint) {
        auto* impl = static_cast<Impl*>(glfwGetWindowUserPointer(window));
        append_utf8(impl->input.text_input_utf8, static_cast<char32_t>(codepoint));
    });
}

VulkanGlfwBackend::~VulkanGlfwBackend() {
    if (impl_) {
        impl_->cleanup_device_resources();
        if (impl_->surface != VK_NULL_HANDLE) {
            vkDestroySurfaceKHR(impl_->instance, impl_->surface, nullptr);
        }
        if (impl_->instance != VK_NULL_HANDLE) {
            vkDestroyInstance(impl_->instance, nullptr);
        }
        if (impl_->window != nullptr) {
            if (impl_->v_resize_cursor != nullptr) {
                glfwDestroyCursor(impl_->v_resize_cursor);
            }
            if (impl_->h_resize_cursor != nullptr) {
                glfwDestroyCursor(impl_->h_resize_cursor);
            }
            if (impl_->hand_cursor != nullptr) {
                glfwDestroyCursor(impl_->hand_cursor);
            }
            if (impl_->arrow_cursor != nullptr) {
                glfwDestroyCursor(impl_->arrow_cursor);
            }
            glfwDestroyWindow(impl_->window);
        }
        glfwTerminate();
    }
}

bool VulkanGlfwBackend::should_close() const {
    return glfwWindowShouldClose(impl_->window) == GLFW_TRUE;
}

void VulkanGlfwBackend::request_close() {
    glfwSetWindowShouldClose(impl_->window, GLFW_TRUE);
}

void VulkanGlfwBackend::set_window_size(std::uint32_t width, std::uint32_t height) {
    glfwSetWindowSize(impl_->window, static_cast<int>(std::max<std::uint32_t>(1u, width)), static_cast<int>(std::max<std::uint32_t>(1u, height)));
}

void VulkanGlfwBackend::minimize_window() {
    glfwIconifyWindow(impl_->window);
}

void VulkanGlfwBackend::restore_window() {
    glfwRestoreWindow(impl_->window);
}

void VulkanGlfwBackend::poll_events() {
    impl_->input.scroll_delta = {};
    impl_->input.text_input_utf8.clear();
    impl_->input.mouse_pressed = {};
    impl_->input.mouse_released = {};
    const auto previous_down = impl_->input.mouse_down;

    glfwPollEvents();
    impl_->input.mouse_position = framebuffer_cursor_position(impl_->window);

    for (std::size_t i = 0; i < impl_->input.mouse_down.size(); ++i) {
        const bool down = glfwGetMouseButton(impl_->window, static_cast<int>(i)) == GLFW_PRESS;
        impl_->input.mouse_down[i] = down;
        impl_->input.mouse_pressed[i] = down && !previous_down[i];
        impl_->input.mouse_released[i] = !down && previous_down[i];
    }

    float xscale = 1.0f;
    float yscale = 1.0f;
    glfwGetWindowContentScale(impl_->window, &xscale, &yscale);
    impl_->input.dpi_scale = (xscale + yscale) * 0.5f;
}

Rect VulkanGlfwBackend::framebuffer_rect() const {
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(impl_->window, &width, &height);
    return Rect {0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)};
}

InputSnapshot VulkanGlfwBackend::input_snapshot() {
    return impl_->input;
}

std::uint32_t VulkanGlfwBackend::upload_font_atlas(const FontAtlas& atlas) {
    if (atlas.config.width == 0 || atlas.config.height == 0 || atlas.pixels.empty()) {
        return 0;
    }
    if (impl_->texture_slots.size() >= max_texture_slots) {
        return 0;
    }
    vkDeviceWaitIdle(impl_->device);
    TextureSlot slot;
    impl_->upload_texture_rgba(slot, font_atlas_rgba(atlas), atlas.config.width, atlas.config.height);
    impl_->allocate_texture_descriptor(slot);
    impl_->update_descriptor_image(slot);
    impl_->texture_slots.push_back(std::move(slot));
    return static_cast<std::uint32_t>(impl_->texture_slots.size() - 1u);
}

void VulkanGlfwBackend::set_cursor(CursorKind cursor_kind) {
    if (impl_->cursor == cursor_kind) {
        return;
    }
    impl_->cursor = cursor_kind;
    GLFWcursor* cursor = impl_->arrow_cursor;
    if (cursor_kind == CursorKind::hand) {
        cursor = impl_->hand_cursor;
    } else if (cursor_kind == CursorKind::h_resize) {
        cursor = impl_->h_resize_cursor;
    } else if (cursor_kind == CursorKind::v_resize) {
        cursor = impl_->v_resize_cursor;
    }
    if (cursor != nullptr) {
        glfwSetCursor(impl_->window, cursor);
    }
}

void VulkanGlfwBackend::render(const DrawList& draw_list) {
    if (impl_->swapchain == VK_NULL_HANDLE) {
        impl_->recreate_swapchain();
        if (impl_->swapchain == VK_NULL_HANDLE) {
            return;
        }
    }

    const Rect viewport = framebuffer_rect();
    if (viewport.width <= 0.0f || viewport.height <= 0.0f) {
        return;
    }

    const auto& backend_texture = impl_->texture_slot(0);
    const auto prepared = prepare_draw_data(draw_list, viewport, impl_->backend_text, backend_texture.width, backend_texture.height);
    impl_->ensure_vertex_buffer(prepared.vertices.size());
    if (!prepared.vertices.empty()) {
        void* mapped = nullptr;
        vkMapMemory(impl_->device, impl_->vertex_memory, 0, sizeof(Vertex) * prepared.vertices.size(), 0, &mapped);
        std::memcpy(mapped, prepared.vertices.data(), sizeof(Vertex) * prepared.vertices.size());
        vkUnmapMemory(impl_->device, impl_->vertex_memory);
    }

    vkWaitForFences(impl_->device, 1, &impl_->in_flight, VK_TRUE, UINT64_MAX);
    vkResetFences(impl_->device, 1, &impl_->in_flight);

    std::uint32_t image_index = 0;
    VkResult acquire = vkAcquireNextImageKHR(impl_->device, impl_->swapchain, UINT64_MAX, impl_->image_available, VK_NULL_HANDLE, &image_index);
    if (acquire == VK_ERROR_OUT_OF_DATE_KHR || impl_->framebuffer_resized) {
        vkResetFences(impl_->device, 1, &impl_->in_flight);
        impl_->recreate_swapchain();
        return;
    }
    require(acquire == VK_SUCCESS || acquire == VK_SUBOPTIMAL_KHR, "Failed to acquire swapchain image");

    const auto command_buffer = impl_->command_buffers[image_index];
    vkResetCommandBuffer(command_buffer, 0);

    VkCommandBufferBeginInfo begin_info {};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    require(vkBeginCommandBuffer(command_buffer, &begin_info) == VK_SUCCESS, "Failed to begin command buffer");

    VkClearValue clear {};
    clear.color = {{0.08f, 0.09f, 0.10f, 1.0f}};
    VkRenderPassBeginInfo render_pass_info {};
    render_pass_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    render_pass_info.renderPass = impl_->render_pass;
    render_pass_info.framebuffer = impl_->framebuffers[image_index];
    render_pass_info.renderArea = {{0, 0}, impl_->swapchain_extent};
    render_pass_info.clearValueCount = 1;
    render_pass_info.pClearValues = &clear;
    vkCmdBeginRenderPass(command_buffer, &render_pass_info, VK_SUBPASS_CONTENTS_INLINE);

    if (!prepared.vertices.empty()) {
        vkCmdBindPipeline(command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, impl_->pipeline);
        VkBuffer buffers[] = {impl_->vertex_buffer};
        VkDeviceSize offsets[] = {0};
        vkCmdBindVertexBuffers(command_buffer, 0, 1, buffers, offsets);
        VkDescriptorSet bound_descriptor = VK_NULL_HANDLE;
        for (const auto& batch : prepared.batches) {
            const auto scissor = to_vk_scissor(batch.clip, viewport);
            if (scissor.extent.width == 0u || scissor.extent.height == 0u || batch.vertex_count == 0u) {
                continue;
            }
            const auto& texture = impl_->texture_slot(batch.texture_id);
            if (texture.descriptor_set != bound_descriptor) {
                bound_descriptor = texture.descriptor_set;
                vkCmdBindDescriptorSets(command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, impl_->pipeline_layout, 0, 1, &bound_descriptor, 0, nullptr);
            }
            vkCmdSetScissor(command_buffer, 0, 1, &scissor);
            vkCmdDraw(command_buffer, batch.vertex_count, 1, batch.first_vertex, 0);
        }
    }
    vkCmdEndRenderPass(command_buffer);
    require(vkEndCommandBuffer(command_buffer) == VK_SUCCESS, "Failed to end command buffer");

    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submit_info {};
    submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit_info.waitSemaphoreCount = 1;
    submit_info.pWaitSemaphores = &impl_->image_available;
    submit_info.pWaitDstStageMask = &wait_stage;
    submit_info.commandBufferCount = 1;
    submit_info.pCommandBuffers = &command_buffer;
    submit_info.signalSemaphoreCount = 1;
    submit_info.pSignalSemaphores = &impl_->render_finished;
    require(vkQueueSubmit(impl_->graphics_queue, 1, &submit_info, impl_->in_flight) == VK_SUCCESS, "Failed to submit draw commands");

    VkPresentInfoKHR present_info {};
    present_info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    present_info.waitSemaphoreCount = 1;
    present_info.pWaitSemaphores = &impl_->render_finished;
    present_info.swapchainCount = 1;
    present_info.pSwapchains = &impl_->swapchain;
    present_info.pImageIndices = &image_index;
    const VkResult present = vkQueuePresentKHR(impl_->present_queue, &present_info);
    if (present == VK_ERROR_OUT_OF_DATE_KHR || present == VK_SUBOPTIMAL_KHR || impl_->framebuffer_resized) {
        impl_->recreate_swapchain();
        return;
    }
    require(present == VK_SUCCESS, "Failed to present swapchain image");
}

} // namespace zgui
