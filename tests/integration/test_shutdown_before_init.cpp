#include <vthread/runtime.hpp>

#include <stdexcept>
#include <iostream>

namespace {

struct noop_error
{
    typedef void result_type;
    void operator()(cxx14::exception_ptr) const {}
};

} // namespace

int main()
{
    vth::shutdown();

    vth::runtime_options options;
    options.worker_count = 1;
    options.on_error = noop_error();

    bool rejected = false;
    try {
        vth::init(options);
    } catch (const std::logic_error&) {
        rejected = true;
    }

    if (!rejected) {
        std::cerr << "init() accepted a shut-down runtime" << std::endl;
        return 1;
    }

    std::cout << "shutdown-before-init test passed" << std::endl;
    return 0;
}
