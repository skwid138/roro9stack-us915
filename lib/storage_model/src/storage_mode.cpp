#include "storage_mode.h"

namespace roro::storage {

Layer layerOf(const Mode& m) {
    switch (m.view) {  // the screens that cover the list
        case View::NoMemory: return Layer::NoMemory;
        case View::Share: return Layer::Share;
        case View::Maintenance: return Layer::Maintenance;
        case View::Editor: return Layer::Editor;
        case View::Viewer: return Layer::Viewer;
        default: break;
    }
    if (m.question) return Layer::Question;
    if (m.view == View::Details) return Layer::Details;
    if (m.reading) return Layer::Reading;
    if (m.working) return Layer::Working;
    return m.view == View::Name ? Layer::Name : Layer::Browse;
}

}  // namespace roro::storage
