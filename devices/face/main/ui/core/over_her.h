#pragma once

#include "planes.h"

// What goes over her face on the unit, each a plane (planes.h)
typedef enum {
    PLANE_MENU,         // the power button's menu
    PLANE_SETTINGS,
    PLANE_BUBBLE,
    PLANE_CARD,         // her question (question_card.c)
} over_her_t;
