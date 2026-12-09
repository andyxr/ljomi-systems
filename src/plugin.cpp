#include "plugin.hpp"

Plugin* pluginInstance;

void init(Plugin* p) {
	pluginInstance = p;
	p->addModel(modelTracker);
	p->addModel(modelVol);
	p->addModel(modelRekja);
}
