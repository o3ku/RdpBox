#include "RdpProcessEventBehavior.h"

namespace rdp::process_event
{
bool isCurrentGeneration(std::uintptr_t currentGeneration, std::uintptr_t eventGeneration)
{
    return currentGeneration == eventGeneration;
}

bool shouldHandleFrameEvent(bool visible,
                            std::uintptr_t currentGeneration,
                            std::uintptr_t eventGeneration)
{
    return visible && isCurrentGeneration(currentGeneration, eventGeneration);
}

bool shouldHandleProcessEvent(std::uintptr_t currentGeneration,
                              std::uintptr_t eventGeneration)
{
    return isCurrentGeneration(currentGeneration, eventGeneration);
}

}
