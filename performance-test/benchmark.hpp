#pragma once

#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace benchmark {

struct Machine {
    virtual ~Machine() = default;
    virtual void dispatch(const std::string &event) = 0;
    virtual bool in(const std::string &state) const = 0;
};

struct Step {
    std::string event;
    std::vector<std::string> states;
};

inline std::vector<Step> read_trace(const char *path)
{
    std::ifstream input(path);
    if (!input) throw std::runtime_error(std::string("cannot open trace: ") + path);
    std::vector<Step> trace;
    for (std::string line; std::getline(input, line);) {
        std::istringstream row(line);
        Step step;
        if (!(row >> step.event) || step.event.front() == '#') continue;
        for (std::string state; row >> state;) step.states.push_back(state);
        if (step.states.empty() || (step.event == "-") != trace.empty())
            throw std::runtime_error("invalid trace row: " + line);
        trace.push_back(std::move(step));
    }
    if (trace.size() < 2 || trace.front().states != trace.back().states)
        throw std::runtime_error("trace must contain events and end in the initial configuration");
    return trace;
}

template<class MachineType>
void check(const MachineType &machine, const Step &step)
{
    for (const auto &state : step.states) {
        const bool active = state.front() != '!';
        if (machine.in(active ? state : state.substr(1)) != active)
            throw std::runtime_error("after '" + step.event + "', expected state " + state);
    }
}

template<class Factory, class Prepare>
int run(int argc, char **argv, Factory factory, Prepare prepare)
{
    try {
        if (argc != 3 && argc != 4)
            throw std::runtime_error("usage: ADAPTER CHART TRACE [TIMED_CYCLES]");
        const auto trace = read_trace(argv[2]);
        auto machine = factory(argv[1]);
        const auto dispatch = prepare(*machine, trace);
        check(*machine, trace.front());
        for (std::size_t i = 1; i < trace.size(); ++i) {
            dispatch(i);
            check(*machine, trace[i]);
        }
        if (argc == 3) return 0;

        std::size_t consumed = 0;
        const std::string count(argv[3]);
        if (count.empty() || count.find_first_not_of("0123456789") != std::string::npos)
            throw std::runtime_error("TIMED_CYCLES must be a positive integer");
        const auto cycles = std::stoull(count, &consumed);
        if (cycles == 0 || consumed != count.size()) throw std::runtime_error("invalid TIMED_CYCLES");
        const auto replay = [&] {
            for (std::size_t i = 1; i < trace.size(); ++i) dispatch(i);
        };
        for (int i = 0; i < 64; ++i) replay();
        const auto start = std::chrono::steady_clock::now();
        for (unsigned long long i = 0; i < cycles; ++i) replay();
        const auto elapsed = std::chrono::steady_clock::now() - start;
        check(*machine, trace.back());
        std::cout << "elapsed_ns="
                  << std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count() << '\n';
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

template<class Factory>
int run(int argc, char **argv, Factory factory)
{
    return run(argc, argv, factory, [](Machine &machine, const std::vector<Step> &trace) {
        return [&machine, &trace](std::size_t i) { machine.dispatch(trace[i].event); };
    });
}

} // namespace benchmark
