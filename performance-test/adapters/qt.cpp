#include "benchmark.hpp"

#include <QCoreApplication>
#include <QEventLoop>
#include <QLoggingCategory>
#include <QScxmlStateMachine>

namespace {

class Machine final : public benchmark::Machine {
    std::unique_ptr<QScxmlStateMachine> machine;
    bool stable = false;

    void wait_for_stable_state() const
    {
        while (!stable) QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents);
    }

public:
    explicit Machine(const std::string &chart)
        : machine(QScxmlStateMachine::fromFile(QString::fromStdString(chart)))
    {
        if (!machine) throw std::runtime_error("Qt could not load " + chart);
        for (const auto &error : machine->parseErrors())
            throw std::runtime_error(error.toString().toStdString());
        QObject::connect(machine.get(), &QScxmlStateMachine::reachedStableState, [this] { stable = true; });
        machine->start();
        wait_for_stable_state();
    }

    void dispatch(const std::string &event) override
    {
        stable = false;
        machine->submitEvent(QString::fromStdString(event));
        wait_for_stable_state();
    }

    bool in(const std::string &state) const override
    {
        return machine->isActive(QString::fromStdString(state));
    }
};

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    QLoggingCategory::setFilterRules(QStringLiteral("qt.scxml*.debug=false\nscxml*.debug=false"));
    return benchmark::run(argc, argv, [](const std::string &path) { return std::make_unique<Machine>(path); });
}
