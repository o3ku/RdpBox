#pragma once

#include <cstdint>

namespace rdp::process_event
{
bool isCurrentGeneration(std::uintptr_t currentGeneration, std::uintptr_t eventGeneration);

bool shouldHandleFrameEvent(bool visible,
                            std::uintptr_t currentGeneration,
                            std::uintptr_t eventGeneration);

bool shouldHandleProcessEvent(std::uintptr_t currentGeneration,
                              std::uintptr_t eventGeneration);

}
