/* Spruce - GPU-accelerated cross-platform UI library
 *
 * Layering:
 *   spruce_ui (this header set)  pure C core: nodes, signals, layout, widgets,
 *                                fonts and a renderer-agnostic draw list.
 *   spruce_vk                    Vulkan 2D renderer consuming SpFrame.
 *   spruce_platform              window/input backends (Wayland, Win32).
 *
 * The UI core never includes Vulkan or OS headers. */
#ifndef SPRUCE_CORE_H
#define SPRUCE_CORE_H

#include "spruce/types.h"
#include "spruce/event.h"
#include "spruce/signal.h"
#include "spruce/node.h"
#include "spruce/theme.h"
#include "spruce/font.h"
#include "spruce/draw.h"
#include "spruce/widgets.h"
#include "spruce/ui.h"
#include "spruce/testing.h"

#define SP_VERSION_MAJOR 0
#define SP_VERSION_MINOR 1
#define SP_VERSION_PATCH 0
#define SP_VERSION_STRING "0.1.0"

#endif /* SPRUCE_CORE_H */
