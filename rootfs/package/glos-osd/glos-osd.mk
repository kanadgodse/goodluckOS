################################################################################
#
# glos-osd
#
################################################################################

GLOS_OSD_SITE = $(GLOS_OSD_PKGDIR)
GLOS_OSD_SITE_METHOD = local
GLOS_OSD_DEPENDENCIES = libgles

define GLOS_OSD_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) -shared -fPIC -Wall \
		-o $(@D)/glos-osd.so $(@D)/glos_osd.c -ldl
endef

define GLOS_OSD_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/glos-osd.so $(TARGET_DIR)/usr/lib/glos-osd.so
endef

$(eval $(generic-package))
