#include "benchmark.hpp"
#include BENCHMARK_HEADER

#include <filesystem>

namespace {

using Chart = BENCHMARK_CLASS;

class Machine final : public benchmark::Machine {
    mutable Chart machine; // The generated In<T>() state query is not const.

public:
    Machine() { machine.init(); }

    void dispatch(const std::string &event) override { machine.dispatch(event); }

    bool in(const std::string &state) const override
    {
        #include BENCHMARK_STATES
        throw std::runtime_error("unknown state: " + state);
    }
};

} // namespace

int main(int argc, char **argv)
{
    return benchmark::run(argc, argv, [](const std::string &path) {
        if (std::filesystem::path(path).stem() != BENCHMARK_CHART)
            throw std::runtime_error("chart does not match the compiled adapter");
        return std::make_unique<Machine>();
    });
}
