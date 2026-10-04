#include <ecs/hello.hpp>

#include <iostream>

int main() {
    // An explicit check stays active in Release, where assert may be disabled.
    if (ecs::hello() != "hello ECS") {
        std::cerr << "Expected the core library to return hello ECS\n";
        return 1;
    }

    return 0;
}
