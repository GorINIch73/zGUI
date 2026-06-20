#include <zgui/ids.hpp>

namespace zgui {
namespace {
constexpr WidgetId fnv_prime = 1099511628211ull;
}

IdStack::Scope::Scope(IdStack& stack, std::string_view part)
    : stack_(&stack) {
    stack_->push(part);
}

IdStack::Scope::~Scope() {
    if (stack_ != nullptr) {
        stack_->pop();
    }
}

IdStack::Scope::Scope(Scope&& other) noexcept
    : stack_(other.stack_) {
    other.stack_ = nullptr;
}

IdStack::Scope& IdStack::Scope::operator=(Scope&& other) noexcept {
    if (this == &other) {
        return *this;
    }
    if (stack_ != nullptr) {
        stack_->pop();
    }
    stack_ = other.stack_;
    other.stack_ = nullptr;
    return *this;
}

WidgetId hash_id(std::string_view text, WidgetId seed) noexcept {
    WidgetId value = seed;
    for (const unsigned char ch : text) {
        value ^= ch;
        value *= fnv_prime;
    }
    return value;
}

void IdStack::push(std::string_view part) {
    stack_.push_back(current_);
    current_ = hash_id(part, current_);
}

void IdStack::pop() noexcept {
    if (stack_.empty()) {
        current_ = 1469598103934665603ull;
        return;
    }
    current_ = stack_.back();
    stack_.pop_back();
}

IdStack::Scope IdStack::scoped(std::string_view part) {
    return Scope {*this, part};
}

WidgetId IdStack::current() const noexcept {
    return current_;
}

WidgetId IdStack::make(std::string_view local) const noexcept {
    return hash_id(local, current_);
}

} // namespace zgui
