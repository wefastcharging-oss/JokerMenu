// Calling the game's script functions ("natives") by their 64-bit id, from the menu's script fiber.
#pragma once
#include <cstdint>
#include <cstring>
#include <type_traits>

#pragma pack(push, 1)
struct Entity {
    uint64_t a = 0, b = 0;  // the game's handles are two VM cells
    bool valid() const { return a != 0 || b != 0; }
    bool operator==(const Entity& o) const { return a == o.a && b == o.b; }
    bool operator!=(const Entity& o) const { return !(*this == o); }
};
struct Vector3 {
    float x = 0, y = 0, z = 0, _w = 0;  // the VM's 16-byte vector: two cells
};
#pragma pack(pop)
static_assert(sizeof(Entity) == 16 && sizeof(Vector3) == 16, "two cells each");

inline Vector3 vec(float x, float y, float z) { return Vector3{x, y, z, 0}; }

namespace jm {

// Filled by the core: the arguments of the call being built, and the call itself.
struct CallFrame {
    uint64_t args[32];
    int argc;
};
CallFrame& frame();
uint64_t* invoke(uint64_t id);  // calls the bound handler with fault protection; zeros when missing or faulted

template <typename T>
inline void push(CallFrame& f, const T& v) {
    static_assert(sizeof(T) <= 16, "one or two cells");
    if (f.argc > 30) return;
    if constexpr (std::is_same_v<T, bool>) {
        f.args[f.argc++] = v ? 1 : 0;
    } else if constexpr (sizeof(T) <= 8) {
        uint64_t c = 0;
        std::memcpy(&c, &v, sizeof(T));
        f.args[f.argc++] = c;
    } else {
        std::memcpy(&f.args[f.argc], &v, sizeof(T));
        f.argc += 2;
    }
}

template <typename R, typename... A>
inline R call(uint64_t id, A... args) {
    CallFrame& f = frame();
    f.argc = 0;
    (push(f, args), ...);
    uint64_t* ret = invoke(id);
    if constexpr (!std::is_void_v<R>) {
        R out{};
        if constexpr (std::is_same_v<R, bool>) out = (ret[0] & 0xFF) != 0;
        else std::memcpy(&out, ret, sizeof(R));
        return out;
    }
}

}  // namespace jm
