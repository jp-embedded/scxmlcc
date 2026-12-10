#include "benchmark.hpp"
#include BENCHMARK_HEADER

#include <filesystem>

namespace {

using Chart = BENCHMARK_CLASS;

class Machine final {
    mutable Chart machine; // The generated In<T>() state query is not const.

public:
    Machine() { machine.init(); }

#ifdef BENCHMARK_EVENTS
    using Event = Chart::event;

    static Event resolve(const std::string &event)
    {
        #include BENCHMARK_EVENTS
        throw std::runtime_error("no generated member pointer for event: " + event);
    }

    void dispatch(Event event) { machine.dispatch(event); }
#else
    using Event = std::string;

    static Event resolve(const std::string &event) { return event; }
    void dispatch(const Event &event) { machine.dispatch(event); }
#endif

    bool in(const std::string &state) const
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
    }, [](Machine &machine, const std::vector<benchmark::Step> &trace) {
        std::vector<Machine::Event> events(trace.size());
        for (std::size_t i = 1; i < trace.size(); ++i)
            events[i] = Machine::resolve(trace[i].event);
        return [&machine, events = std::move(events)](std::size_t i) { machine.dispatch(events[i]); };
    });
}
