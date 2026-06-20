#pragma once

#include <cstdint>
#include <vector>
#include <string_view>

namespace zgui {

using WidgetId = std::uint64_t;

[[nodiscard]] WidgetId hash_id(std::string_view text, WidgetId seed = 1469598103934665603ull) noexcept;

class IdStack {
public:
    class Scope {
    public:
        Scope() = default;
        Scope(IdStack& stack, std::string_view part);
        ~Scope();

        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;
        Scope(Scope&& other) noexcept;
        Scope& operator=(Scope&& other) noexcept;

    private:
        IdStack* stack_ = nullptr;
    };

    void push(std::string_view part);
    void pop() noexcept;
    [[nodiscard]] Scope scoped(std::string_view part);
    [[nodiscard]] WidgetId current() const noexcept;
    [[nodiscard]] WidgetId make(std::string_view local) const noexcept;

private:
    WidgetId current_ = 1469598103934665603ull;
    std::vector<WidgetId> stack_;
};

} // namespace zgui
