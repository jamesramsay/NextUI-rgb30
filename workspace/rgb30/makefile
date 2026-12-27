###########################################################

ifeq (,$(PLATFORM))
PLATFORM=$(UNION_PLATFORM)
endif

ifeq (,$(PLATFORM))
$(error please specify PLATFORM, eg. PLATFORM=rgb30 make)
endif

###########################################################

all: readmes

# dArkOS ships the runtime libraries (SDL2, Mali GLES, ALSA), so there is
# nothing extra to build or stage.
early:

clean:

###########################################################

include ../all/readmes/makefile
