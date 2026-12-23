# SPDX-License-Identifier: MIT
"""Numbers the course scripts share with the C++, which defines each of them. Most scripts run outside Unreal (the
CourseGis environment), so they cannot ask the engine; they import these copies, and test_course_constants.py fails
when one differs from its C++ definition or when a script keeps a copy of its own."""

# Width of the course grid's squares in terrain-local metres: an imported course's ground is built in them and its
# turf streams in by them.
TILE_M = 64.0

# Gravity and air drag FXS_WaterSplash's drops fly under. OpenGolfSplash works out from the same two where and when
# the drops land, for the ripple simulation's drop splashes.
GRAVITY_CM_S2 = 981.0
DROP_DRAG_PER_S = 0.6

# Where each value is defined: the header, relative to the project, and the C++ name.
CPP_SOURCES = {
    "TILE_M": ("Plugins/OpenGolfCourse/Source/OpenGolfCourse/Public/OpenGolfTerrain.h", "SquareM"),
    "GRAVITY_CM_S2": ("Plugins/OpenGolfCourse/Source/OpenGolfCourse/Public/OpenGolfWaterEffects.h", "GravityCmS2"),
    "DROP_DRAG_PER_S": ("Plugins/OpenGolfCourse/Source/OpenGolfCourse/Public/OpenGolfWaterEffects.h", "DropDragPerS"),
}
