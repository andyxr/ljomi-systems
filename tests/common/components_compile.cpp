// Compile-only check (-fsyntax-only, see tests/run.sh): the component library generator's C++ builds against the
// Rack SDK for every control type. The header is generated from tests/common/components.json into tests/out/.
#include "plugin.hpp"
#include "CustomComponents.hpp"

static void use(Module* m) {
	createParamCentered<TestKnob>(Vec(0, 0), m, 0);
	createParamCentered<TestSwitch>(Vec(0, 0), m, 1);
	createParamCentered<TestButton>(Vec(0, 0), m, 2);
	createLightParamCentered<TestLitLatch<MediumSimpleLight<RedLight>>>(Vec(0, 0), m, 3, 0);
	createInputCentered<TestJack>(Vec(0, 0), m, 0);
	createOutputCentered<TestJack>(Vec(0, 0), m, 0);
}
void (*components_compile_use)(Module*) = use;
