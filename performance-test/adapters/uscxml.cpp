#include "benchmark.hpp"

#include <uscxml/Interpreter.h>
#include <uscxml/interpreter/InterpreterImpl.h>
#include <uscxml/messages/Event.h>
#include <uscxml/plugins/Factory.h>

#include <memory>
#include <string>

namespace {

class USCXMLMachine : public benchmark::Machine {
public:
   explicit USCXMLMachine(const std::string& chart)
       : interpreter_(uscxml::Interpreter::fromURL(chart)) {
      interpreter_.getActionLanguage()->microStepper =
         uscxml::Factory::getInstance()->createMicroStepper(
            USCXML_MICROSTEPPER, interpreter_.getImpl().get());
      stepToStable();
   }

   void dispatch(const std::string& event) override {
      interpreter_.receive(uscxml::Event(event, uscxml::Event::EXTERNAL));
      stepToStable();
   }

   bool in(const std::string& state) const override {
      return interpreter_.isInState(state);
   }

private:
   void stepToStable() {
      uscxml::InterpreterState state;
      do {
         state = interpreter_.step(0);
      } while (state != uscxml::USCXML_IDLE &&
               state != uscxml::USCXML_MACROSTEPPED &&
               state != uscxml::USCXML_FINISHED);
   }

   mutable uscxml::Interpreter interpreter_;
};

} // namespace

int main(int argc, char** argv) {
   const auto factory = [](const std::string& chart) -> std::unique_ptr<benchmark::Machine> {
      return std::unique_ptr<benchmark::Machine>(new USCXMLMachine(chart));
   };
   return benchmark::run(argc, argv, factory);
}
