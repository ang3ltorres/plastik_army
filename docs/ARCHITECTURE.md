# Architecture

Game owns SDL input, the fixed 60 Hz loop, simplegl GLES rendering and audio. Map owns Jolt, geometry and actors. The sibling simplegl project builds dependencies including Jolt, fastgltf, miniaudio, FreeType and ENet. Keep mission-specific rules out of the engine.
