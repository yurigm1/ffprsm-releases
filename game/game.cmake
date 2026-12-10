# GAME FILE: build inputs that are not part of the public source. Included by CMakeLists.txt.
if (NOT EXISTS ${ROOT}/game/generated/ffpr_key.inc)
    message(FATAL_ERROR
        "game/generated/ffpr_key.inc is missing.\n"
        "This file holds the save encryption parameters of the game. It is not included in the public source: you must supply it "
        "yourself (see 'Build from source' in the README). Without it the app cannot read or write the game's saves, so the build stops here.")
endif ()
if (NOT EXISTS ${ROOT}/game/generated/ffpr_item_details.inc)
    message(STATUS "game/generated/ffpr_item_details.inc is absent: lite build (no item descriptions, stats or equip lists on the Minus page)")
endif ()
if (NOT EXISTS ${ROOT}/game/generated/ffpr_key_item_descriptions.inc)
    message(STATUS "game/generated/ffpr_key_item_descriptions.inc is absent: lite build (key item confirmations show the name and the warning only)")
endif ()
