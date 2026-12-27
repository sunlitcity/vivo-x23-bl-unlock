// SPDX-License-Identifier: GPL-2.0-only
/*
 * DRM MIPI-DSI panel driver for vivo X23 (PD1809) Samsung SOFEG04 1080x2340 AMOLED.
 * Command-mode 4-lane panel with 10-bit DCS 0x51 backlight and full power-down support.
 */

#include <linux/backlight.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/regulator/consumer.h>

#include <video/mipi_display.h>

#include <drm/drm_mipi_dsi.h>
#include <drm/drm_modes.h>
#include <drm/drm_panel.h>

struct sofeg04_panel {
	struct drm_panel panel;
	struct mipi_dsi_device *dsi;
	struct regulator_bulk_data supplies[2];
	struct gpio_desc *reset_gpio;
	bool prepared;
};

static inline struct sofeg04_panel *to_sofeg04_panel(struct drm_panel *panel)
{
	return container_of(panel, struct sofeg04_panel, panel);
}

static void sofeg04_reset(struct sofeg04_panel *ctx)
{
	/* Stock qcom,mdss-dsi-reset-sequence = <1 6 0 3 1 6> (physical HIGH/LOW/HIGH) */
	gpiod_set_value_cansleep(ctx->reset_gpio, 0);
	usleep_range(6000, 7000);
	gpiod_set_value_cansleep(ctx->reset_gpio, 1);
	usleep_range(3000, 4000);
	gpiod_set_value_cansleep(ctx->reset_gpio, 0);
	usleep_range(10000, 12000);
}

static int sofeg04_on(struct mipi_dsi_device *dsi)
{
	struct mipi_dsi_multi_context dsi_ctx = { .dsi = dsi };

	dsi->mode_flags |= MIPI_DSI_MODE_LPM;

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x9f, 0xa5, 0xa5);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x11, 0x00);
	mipi_dsi_msleep(&dsi_ctx, 5);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x9f, 0x5a, 0x5a);

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x6e);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb9, 0x81);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x09);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xef, 0x31);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0xa5, 0xa5);
	mipi_dsi_msleep(&dsi_ctx, 16);

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x07);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xcd, 0x12);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0xa5, 0xa5);

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x9f, 0xa5, 0xa5);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x35, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x9f, 0x5a, 0x5a);

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xfc, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x01);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xe3, 0x88);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x07);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xed, 0x67);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xfc, 0xa5, 0xa5);

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x07);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb7, 0x01);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0xa5, 0xa5);

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x53, 0x20);
	mipi_dsi_msleep(&dsi_ctx, 101);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x55, 0x00);

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x9f, 0xa5, 0xa5);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x29, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x9f, 0x5a, 0x5a);

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0xde);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb9, 0x48);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x81, 0x90);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb1,
				     0x00, 0x00, 0xff, 0x03, 0x00, 0x15, 0xff, 0x02,
				     0x03, 0x0d, 0xff, 0x1d, 0xff, 0xee, 0xff, 0x0f,
				     0xf1, 0xff, 0xf8, 0x01, 0xff, 0xff, 0xff);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb6, 0x00, 0x02);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb3,
				     0x00, 0xc0, 0x0f, 0x02, 0x9a, 0x00, 0x5c, 0x02,
				     0x89, 0x00, 0x62, 0x01, 0x84, 0x00, 0xaf, 0x01,
				     0xd2, 0x00, 0xd3, 0x05, 0x00, 0x13, 0x63, 0x07,
				     0x79, 0x0c, 0xd9, 0x64, 0x00, 0x70, 0x94, 0x00,
				     0x32, 0xdc, 0x88, 0x91, 0x00, 0xa3, 0xab, 0x06,
				     0xda, 0x8d, 0x65, 0x72, 0x49);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x83, 0x80);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0xa5, 0xa5);

	return dsi_ctx.accum_err;
}

static int sofeg04_off(struct mipi_dsi_device *dsi)
{
	struct mipi_dsi_multi_context dsi_ctx = { .dsi = dsi };

	dsi->mode_flags |= MIPI_DSI_MODE_LPM;

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x9f, 0xa5, 0xa5);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x28, 0x00);
	mipi_dsi_msleep(&dsi_ctx, 17);

	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xf0, 0x5a, 0x5a);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xb0, 0x50);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xb9, 0x82);
	mipi_dsi_generic_write_seq_multi(&dsi_ctx, 0xf0, 0xa5, 0xa5);
	mipi_dsi_msleep(&dsi_ctx, 17);

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x10, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x9f, 0x5a, 0x5a);

	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0x5a, 0x5a);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xb0, 0x05);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf4, 0x01);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xf0, 0xa5, 0xa5);
	mipi_dsi_msleep(&dsi_ctx, 151);

	return dsi_ctx.accum_err;
}

static int sofeg04_prepare(struct drm_panel *panel)
{
	struct sofeg04_panel *ctx = to_sofeg04_panel(panel);
	struct device *dev = &ctx->dsi->dev;
	int ret;

	ret = regulator_bulk_enable(ARRAY_SIZE(ctx->supplies), ctx->supplies);
	if (ret < 0) {
		dev_err(dev, "Failed to enable regulators: %d\n", ret);
		return ret;
	}
	usleep_range(10000, 12000);

	sofeg04_reset(ctx);

	ret = sofeg04_on(ctx->dsi);
	if (ret < 0) {
		dev_err(dev, "Failed to initialize panel: %d\n", ret);
		gpiod_set_value_cansleep(ctx->reset_gpio, 1);
		regulator_bulk_disable(ARRAY_SIZE(ctx->supplies), ctx->supplies);
		return ret;
	}

	ctx->prepared = true;
	return 0;
}

static int sofeg04_disable(struct drm_panel *panel)
{
	struct sofeg04_panel *ctx = to_sofeg04_panel(panel);
	int ret;

	ret = sofeg04_off(ctx->dsi);
	if (ret < 0)
		dev_err(&ctx->dsi->dev, "Failed to disable panel: %d\n", ret);

	return 0;
}

static int sofeg04_unprepare(struct drm_panel *panel)
{
	struct sofeg04_panel *ctx = to_sofeg04_panel(panel);

	ctx->prepared = false;
	gpiod_set_value_cansleep(ctx->reset_gpio, 1);
	usleep_range(5000, 6000);
	regulator_bulk_disable(ARRAY_SIZE(ctx->supplies), ctx->supplies);

	return 0;
}

static const struct drm_display_mode sofeg04_mode = {
	.clock = (1080 + 56 + 16 + 80) * (2340 + 28 + 4 + 72) * 60 / 1000,
	.hdisplay = 1080,
	.hsync_start = 1080 + 56,
	.hsync_end = 1080 + 56 + 16,
	.htotal = 1080 + 56 + 16 + 80,
	.vdisplay = 2340,
	.vsync_start = 2340 + 28,
	.vsync_end = 2340 + 28 + 4,
	.vtotal = 2340 + 28 + 4 + 72,
	.width_mm = 68,
	.height_mm = 148,
};

static int sofeg04_get_modes(struct drm_panel *panel,
			     struct drm_connector *connector)
{
	struct drm_display_mode *mode;

	mode = drm_mode_duplicate(connector->dev, &sofeg04_mode);
	if (!mode)
		return -ENOMEM;

	drm_mode_set_name(mode);

	mode->type = DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED;
	connector->display_info.width_mm = mode->width_mm;
	connector->display_info.height_mm = mode->height_mm;
	drm_mode_probed_add(connector, mode);

	return 1;
}

static const struct drm_panel_funcs sofeg04_panel_funcs = {
	.prepare = sofeg04_prepare,
	.disable = sofeg04_disable,
	.unprepare = sofeg04_unprepare,
	.get_modes = sofeg04_get_modes,
};

static int sofeg04_bl_update_status(struct backlight_device *bl)
{
	struct sofeg04_panel *ctx = bl_get_data(bl);
	u16 brightness = backlight_get_brightness(bl);

	if (!ctx->prepared)
		return 0;

	return mipi_dsi_dcs_set_display_brightness_large(ctx->dsi, brightness);
}

static int sofeg04_bl_get_brightness(struct backlight_device *bl)
{
	struct sofeg04_panel *ctx = bl_get_data(bl);
	u16 brightness = bl->props.brightness;

	if (!ctx->prepared)
		return 0;

	if (mipi_dsi_dcs_get_display_brightness_large(ctx->dsi, &brightness) < 0)
		return bl->props.brightness;

	return brightness;
}

static const struct backlight_ops sofeg04_bl_ops = {
	.update_status = sofeg04_bl_update_status,
	.get_brightness = sofeg04_bl_get_brightness,
};

static struct backlight_device *
sofeg04_create_backlight(struct sofeg04_panel *ctx)
{
	struct device *dev = &ctx->dsi->dev;
	const struct backlight_properties props = {
		.type = BACKLIGHT_RAW,
		.brightness = 320,
		.max_brightness = 1023,
	};

	return devm_backlight_device_register(dev, dev_name(dev), dev, ctx,
					      &sofeg04_bl_ops, &props);
}

static int sofeg04_probe(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	struct sofeg04_panel *ctx;
	int ret;

	ctx = devm_drm_panel_alloc(dev, struct sofeg04_panel, panel,
				   &sofeg04_panel_funcs,
				   DRM_MODE_CONNECTOR_DSI);
	if (IS_ERR(ctx))
		return PTR_ERR(ctx);

	ctx->supplies[0].supply = "vddio";
	ctx->supplies[1].supply = "vci";
	ret = devm_regulator_bulk_get(dev, ARRAY_SIZE(ctx->supplies), ctx->supplies);
	if (ret < 0)
		return dev_err_probe(dev, ret, "Failed to get regulators\n");

	ctx->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(ctx->reset_gpio))
		return dev_err_probe(dev, PTR_ERR(ctx->reset_gpio),
				     "Failed to get reset-gpios\n");

	ctx->dsi = dsi;
	mipi_dsi_set_drvdata(dsi, ctx);

	dsi->lanes = 4;
	dsi->format = MIPI_DSI_FMT_RGB888;
	dsi->mode_flags = MIPI_DSI_MODE_VIDEO_BURST |
			  MIPI_DSI_CLOCK_NON_CONTINUOUS | MIPI_DSI_MODE_LPM;

	ctx->panel.prepare_prev_first = true;

	ctx->panel.backlight = sofeg04_create_backlight(ctx);
	if (IS_ERR(ctx->panel.backlight))
		return dev_err_probe(dev, PTR_ERR(ctx->panel.backlight),
				     "Failed to create backlight\n");

	ret = devm_drm_panel_add(dev, &ctx->panel);
	if (ret)
		return ret;

	ret = devm_mipi_dsi_attach(dev, dsi);
	if (ret < 0)
		return dev_err_probe(dev, ret, "Failed to attach to DSI host\n");

	return 0;
}

static const struct of_device_id sofeg04_of_match[] = {
	{ .compatible = "vivo,pd1809-sofeg04" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, sofeg04_of_match);

static struct mipi_dsi_driver sofeg04_driver = {
	.probe = sofeg04_probe,
	.driver = {
		.name = "panel-vivo-pd1809-sofeg04",
		.of_match_table = sofeg04_of_match,
	},
};
module_mipi_dsi_driver(sofeg04_driver);

MODULE_AUTHOR("sunlitcity");
MODULE_DESCRIPTION("DRM driver for vivo X23 (PD1809) Samsung SOFEG04 AMOLED panel");
MODULE_LICENSE("GPL");
