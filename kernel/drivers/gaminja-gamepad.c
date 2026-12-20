// SPDX-License-Identifier: GPL-2.0
/*
 * Gamepad driver for the Gaminja K36 (Allwinner A33).
 *
 * The buttons are plain GPIOs. The sticks go through a TI ADS1015 I2C ADC
 * (stock kernel: ads1015 driver + "adc-joypad"), which mainline exposes
 * as IIO channels.
 *
 * Buttons and sticks are reported as one input device that matches the
 * GA36-MB Gamepad (name, bus, key set and axis ranges). goodluckOS's SDL,
 * RetroArch and udev configs key off those, so they apply unchanged.
 */

#include <linux/gpio/consumer.h>
#include <linux/iio/consumer.h>
#include <linux/input.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>

#define POLL_MS		10
#define AXIS_MAX	255
#define AXIS_MID	128

/*
 * Starting half-range, in raw ADC counts, before the stick has been pushed
 * to its edges. At the DT's +/-4.096 V gain one count is 2 mV, so this is
 * about +/-0.6 V. Each side widens to the furthest reading seen.
 */
#define INITIAL_SPAN	300

/* The GA36-MB driver's key set, so SDL's button numbering matches it */
static const struct {
	const char *con_id;
	unsigned int code;
} gamepad_keys[] = {
	{ "dpad-up",	BTN_DPAD_UP },
	{ "dpad-down",	BTN_DPAD_DOWN },
	{ "dpad-left",	BTN_DPAD_LEFT },
	{ "dpad-right",	BTN_DPAD_RIGHT },
	{ "btn-a",	BTN_A },
	{ "btn-b",	BTN_B },
	{ "btn-x",	BTN_X },
	{ "btn-y",	BTN_Y },
	{ "btn-rb",	BTN_TR },
	{ "btn-rt",	BTN_TR2 },
	{ "btn-lb",	BTN_TL },
	{ "btn-lt",	BTN_TL2 },
	{ "btn-thumbr",	BTN_THUMBR },
	{ "btn-thumbl",	BTN_THUMBL },
	{ "btn-start",	BTN_START },
	{ "btn-select",	BTN_SELECT },
	{ "btn-fn",	BTN_MODE },
};

static const struct {
	const char *name;	/* io-channel-names entry */
	const char *invert;	/* DT flag */
	unsigned int code;
} gamepad_axes[] = {
	{ "x",	"invert-x",	ABS_X },
	{ "y",	"invert-y",	ABS_Y },
	{ "rx",	"invert-rx",	ABS_RX },
	{ "ry",	"invert-ry",	ABS_RY },
};

struct gamepad_axis {
	struct iio_channel *chan;
	bool invert;
	int center;
	int span_lo;	/* counts from center to the lowest reading seen */
	int span_hi;	/* counts from center to the highest reading seen */
};

struct gamepad {
	struct device *dev;
	struct input_dev *idev;
	struct gpio_desc *keys[ARRAY_SIZE(gamepad_keys)];
	struct gamepad_axis axes[ARRAY_SIZE(gamepad_axes)];
};

static int gamepad_axis_value(struct gamepad_axis *ax, int raw)
{
	int d = raw - ax->center;
	int v;

	if (d < 0) {
		if (-d > ax->span_lo)
			ax->span_lo = -d;
		v = AXIS_MID + d * AXIS_MID / ax->span_lo;
	} else {
		if (d > ax->span_hi)
			ax->span_hi = d;
		v = AXIS_MID + d * (AXIS_MAX - AXIS_MID) / ax->span_hi;
	}

	v = clamp(v, 0, AXIS_MAX);
	return ax->invert ? AXIS_MAX - v : v;
}

static void gamepad_poll(struct input_dev *idev)
{
	struct gamepad *gp = input_get_drvdata(idev);
	int i, raw;

	for (i = 0; i < ARRAY_SIZE(gamepad_keys); i++)
		if (gp->keys[i])
			input_report_key(idev, gamepad_keys[i].code,
					 gpiod_get_value_cansleep(gp->keys[i]) > 0);

	for (i = 0; i < ARRAY_SIZE(gamepad_axes); i++) {
		struct gamepad_axis *ax = &gp->axes[i];

		if (!ax->chan || iio_read_channel_raw(ax->chan, &raw) < 0)
			continue;
		input_report_abs(idev, gamepad_axes[i].code,
				 gamepad_axis_value(ax, raw));
	}

	input_sync(idev);
}

static int gamepad_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct gamepad *gp;
	int i, err, raw;

	gp = devm_kzalloc(dev, sizeof(*gp), GFP_KERNEL);
	if (!gp)
		return -ENOMEM;
	gp->dev = dev;

	for (i = 0; i < ARRAY_SIZE(gamepad_keys); i++) {
		gp->keys[i] = devm_gpiod_get_optional(dev, gamepad_keys[i].con_id,
						      GPIOD_IN);
		if (IS_ERR(gp->keys[i]))
			return dev_err_probe(dev, PTR_ERR(gp->keys[i]),
					     "cannot get %s GPIO\n",
					     gamepad_keys[i].con_id);
	}

	for (i = 0; i < ARRAY_SIZE(gamepad_axes); i++) {
		struct gamepad_axis *ax = &gp->axes[i];

		ax->chan = devm_iio_channel_get(dev, gamepad_axes[i].name);
		if (IS_ERR(ax->chan)) {
			err = PTR_ERR(ax->chan);
			/* The ADC may not have probed yet */
			if (err == -EPROBE_DEFER)
				return err;
			dev_warn(dev, "no \"%s\" channel (%d), axis disabled\n",
				 gamepad_axes[i].name, err);
			ax->chan = NULL;
			continue;
		}

		ax->invert = device_property_read_bool(dev, gamepad_axes[i].invert);
		ax->span_lo = INITIAL_SPAN;
		ax->span_hi = INITIAL_SPAN;

		/* Sticks are assumed to be at rest while the system boots */
		err = iio_read_channel_raw(ax->chan, &raw);
		if (err < 0)
			return dev_err_probe(dev, err, "cannot read \"%s\" channel\n",
					     gamepad_axes[i].name);
		ax->center = raw;
		dev_info(dev, "%s center: %d\n", gamepad_axes[i].name, raw);
	}

	gp->idev = devm_input_allocate_device(dev);
	if (!gp->idev)
		return -ENOMEM;

	/* Same name and bus as the GA36-MB: the SDL GUID is built from them */
	gp->idev->name = "GA36-MB Gamepad";
	gp->idev->id.bustype = BUS_HOST;
	input_set_drvdata(gp->idev, gp);

	for (i = 0; i < ARRAY_SIZE(gamepad_axes); i++)
		input_set_abs_params(gp->idev, gamepad_axes[i].code,
				     0, AXIS_MAX, 15, 2);

	for (i = 0; i < ARRAY_SIZE(gamepad_keys); i++)
		input_set_capability(gp->idev, EV_KEY, gamepad_keys[i].code);

	err = input_setup_polling(gp->idev, gamepad_poll);
	if (err)
		return err;
	input_set_poll_interval(gp->idev, POLL_MS);

	err = input_register_device(gp->idev);
	if (err)
		return dev_err_probe(dev, err, "cannot register input device\n");

	dev_info(dev, "Gaminja K36 gamepad initialized\n");
	return 0;
}

static const struct of_device_id gamepad_of_match[] = {
	{ .compatible = "gaminja,k36-gamepad" },
	{ }
};
MODULE_DEVICE_TABLE(of, gamepad_of_match);

static struct platform_driver gamepad_driver = {
	.driver = {
		.name = "gaminja-k36-gamepad",
		.of_match_table = gamepad_of_match,
	},
	.probe = gamepad_probe,
};
module_platform_driver(gamepad_driver);

MODULE_DESCRIPTION("Gaminja K36 Gamepad Driver");
MODULE_LICENSE("GPL");
