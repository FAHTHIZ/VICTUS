# SPDX-License-Identifier: Apache-2.0
gamut_add_module(animation
    SOURCES src/clip.cpp src/animator.cpp src/controller.cpp src/sprite.cpp src/sprite_atlas.cpp src/ik.cpp src/ik_rig.cpp src/controller_edit.cpp src/foot_placement.cpp
    src/retarget.cpp src/crowd.cpp src/spring.cpp src/spring_bone.cpp src/hand_pose.cpp src/body_shape.cpp src/lipsync.cpp src/lipsync_text.cpp src/eyes.cpp src/face_channels.cpp src/expression.cpp src/face_performance.cpp src/motion_matching.cpp
    DEPS GAMUT::Scene GAMUT::Gameplay)
