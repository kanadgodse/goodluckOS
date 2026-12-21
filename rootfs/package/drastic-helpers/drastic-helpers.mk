################################################################################
#
# drastic-helpers
#
################################################################################

DRASTIC_HELPERS_SITE = $(DRASTIC_HELPERS_PKGDIR)
DRASTIC_HELPERS_SITE_METHOD = local
DRASTIC_HELPERS_DEPENDENCIES = sdl2

define DRASTIC_HELPERS_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) -shared -fPIC -Wall \
		-o $(@D)/drastic_shim.so $(@D)/drastic_shim.c -ldl
	$(TARGET_CC) $(TARGET_CFLAGS) -Wall \
		-o $(@D)/drastic-keys $(@D)/drastic_keys.c $(TARGET_LDFLAGS)
endef

define DRASTIC_HELPERS_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/drastic_shim.so $(TARGET_DIR)/usr/lib/drastic-helpers/drastic_shim.so
	$(INSTALL) -D -m 0755 $(@D)/drastic-keys $(TARGET_DIR)/usr/bin/drastic-keys
	$(INSTALL) -D -m 0755 $(@D)/launch.sh $(TARGET_DIR)/usr/share/drastic-helpers/launch.sh
	$(INSTALL) -D -m 0644 $(@D)/drastic.cfg $(TARGET_DIR)/usr/share/drastic-helpers/drastic.cfg
endef

$(eval $(generic-package))
