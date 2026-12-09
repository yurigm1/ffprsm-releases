# GAME FILE: included by Makefile.host. Without the save key file (public source) the host build is a "lite" build: only the
# framework tests run; the game tests need the key and the owner's saves.
ifeq ($(wildcard game/generated/ffpr_key.inc),)
LITE := 1
LITE_DEFS := -DFFPR_LITE_NO_KEY
LITE_NOTICE := NOTICE: game/generated/ffpr_key.inc is absent (public source): only the framework tests were built and run. The game tests need the key and saves of your own game.
endif
