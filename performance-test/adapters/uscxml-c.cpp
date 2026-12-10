#include "benchmark.hpp"

#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>

extern "C" {
int uscxml_c_initialize(void);
int uscxml_c_dispatch(const char *event);
int uscxml_c_in(const char *state);
}

namespace {

class USCXMLCMachine final : public benchmark::Machine {
public:
    USCXMLCMachine()
    {
        const int result = uscxml_c_initialize();
        if (result != 0)
            throw std::runtime_error("uSCXML generated C initialization failed with status " + std::to_string(result));
    }

    void dispatch(const std::string &event) override
    {
        const int result = uscxml_c_dispatch(event.c_str());
        if (result != 0)
            throw std::runtime_error("uSCXML generated C dispatch failed with status " + std::to_string(result));
    }

    bool in(const std::string &state) const override
    {
        return uscxml_c_in(state.c_str()) != 0;
    }
};

} // namespace

int main(int argc, char **argv)
{
    return benchmark::run(argc, argv, [](const std::string &chart) {
        if (std::filesystem::path(chart).stem() != BENCHMARK_CHART)
            throw std::runtime_error("chart does not match the compiled adapter");
        return std::make_unique<USCXMLCMachine>();
    });
}
