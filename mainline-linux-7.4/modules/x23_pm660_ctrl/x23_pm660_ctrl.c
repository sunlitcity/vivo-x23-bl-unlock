// SPDX-License-Identifier: GPL-2.0-only
/*
 * vivo X23 (PM660 SMB2) Hardware Charging Passthrough & Battery Protection Control
 *
 * Exposes safe sysfs controls under /sys/kernel/x23_pm660/:
 *   - charging_enable  (0 = hardware passthrough/bypass, 1 = normal charging)
 *   - usbin_suspend    (0 = USB power active, 1 = suspend USB / discharge battery)
 *   - float_voltage_mv (3600..4400 mV, hardware float voltage cap in 7.5 mV steps)
 *   - input_current_ma (300..2000 mA, USB input current limit in 25 mA steps)
 *   - status           (decoded PM660 SMB2 status registers)
 */
#include <linux/device.h>
#include <linux/kobject.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/sysfs.h>

#define PM660_CHGR_BASE			0x1000
#define REG_CHGR_STATUS_1		(PM660_CHGR_BASE + 0x06)
#define REG_CHGR_STATUS_2		(PM660_CHGR_BASE + 0x07)
#define REG_CHARGING_ENABLE_CMD		(PM660_CHGR_BASE + 0x42)
#define REG_CHGR_CFG2			(PM660_CHGR_BASE + 0x51)
#define REG_FLOAT_VOLTAGE_CFG		(PM660_CHGR_BASE + 0x70)
#define REG_USBIN_CMD_IL		(PM660_CHGR_BASE + 0x340)
#define REG_USBIN_ICL_OPTIONS		(PM660_CHGR_BASE + 0x366)
#define REG_USBIN_CURRENT_LIMIT_CFG	(PM660_CHGR_BASE + 0x370)
#define REG_ICL_STATUS			(PM660_CHGR_BASE + 0x607)

#define CHARGING_ENABLE_BIT		BIT(0)
#define CHG_EN_SRC_BIT			BIT(7)
#define USBIN_SUSPEND_BIT		BIT(0)
#define USBIN_MODE_CHG_BIT		BIT(0)
#define USB51_MODE_BIT			BIT(1)

#define FV_MIN_UV			3487500
#define FV_STEP_UV			7500
#define FV_MAX_RAW			0x7A /* 4402.5 mV */
#define ICL_STEP_MA			25

static struct platform_device *chg_pdev;
static struct regmap *pm660_regmap;
static struct kobject *x23_kobj;

static const char * const chg_states[] = {
	"Trickle", "Pre-charge", "Fast-charge", "Full-on",
	"Taper", "Terminate", "Inhibit", "Disabled"
};

static ssize_t charging_enable_show(struct kobject *kobj,
				    struct kobj_attribute *attr, char *buf)
{
	unsigned int val = 0;
	int ret = regmap_read(pm660_regmap, REG_CHARGING_ENABLE_CMD, &val);

	if (ret)
		return ret;
	return sysfs_emit(buf, "%u\n", !!(val & CHARGING_ENABLE_BIT));
}

static ssize_t charging_enable_store(struct kobject *kobj,
				     struct kobj_attribute *attr,
				     const char *buf, size_t count)
{
	bool enable;
	int ret;

	ret = kstrtobool(buf, &enable);
	if (ret)
		return ret;

	ret = regmap_update_bits(pm660_regmap, REG_CHGR_CFG2, CHG_EN_SRC_BIT, 0);
	if (ret)
		return ret;

	ret = regmap_update_bits(pm660_regmap, REG_CHARGING_ENABLE_CMD,
				 CHARGING_ENABLE_BIT,
				 enable ? CHARGING_ENABLE_BIT : 0);
	return ret ? ret : count;
}

static ssize_t usbin_suspend_show(struct kobject *kobj,
				  struct kobj_attribute *attr, char *buf)
{
	unsigned int val = 0;
	int ret = regmap_read(pm660_regmap, REG_USBIN_CMD_IL, &val);

	if (ret)
		return ret;
	return sysfs_emit(buf, "%u\n", !!(val & USBIN_SUSPEND_BIT));
}

static ssize_t usbin_suspend_store(struct kobject *kobj,
				   struct kobj_attribute *attr,
				   const char *buf, size_t count)
{
	bool suspend;
	int ret;

	ret = kstrtobool(buf, &suspend);
	if (ret)
		return ret;

	ret = regmap_update_bits(pm660_regmap, REG_USBIN_CMD_IL,
				 USBIN_SUSPEND_BIT,
				 suspend ? USBIN_SUSPEND_BIT : 0);
	return ret ? ret : count;
}

static ssize_t float_voltage_mv_show(struct kobject *kobj,
				     struct kobj_attribute *attr, char *buf)
{
	unsigned int raw = 0;
	int ret = regmap_read(pm660_regmap, REG_FLOAT_VOLTAGE_CFG, &raw);
	unsigned int mv;

	if (ret)
		return ret;
	mv = (FV_MIN_UV + (raw & 0x7f) * FV_STEP_UV) / 1000;
	return sysfs_emit(buf, "%u\n", mv);
}

static ssize_t float_voltage_mv_store(struct kobject *kobj,
				      struct kobj_attribute *attr,
				      const char *buf, size_t count)
{
	unsigned int mv, raw;
	int ret;

	ret = kstrtouint(buf, 10, &mv);
	if (ret)
		return ret;
	if (mv < 3600 || mv > 4400)
		return -EINVAL;

	raw = ((mv * 1000) - FV_MIN_UV) / FV_STEP_UV;
	if (raw > FV_MAX_RAW)
		raw = FV_MAX_RAW;

	ret = regmap_write(pm660_regmap, REG_FLOAT_VOLTAGE_CFG, raw);
	return ret ? ret : count;
}

static ssize_t input_current_ma_show(struct kobject *kobj,
				     struct kobj_attribute *attr, char *buf)
{
	unsigned int cfg = 0, act = 0;

	regmap_read(pm660_regmap, REG_USBIN_CURRENT_LIMIT_CFG, &cfg);
	regmap_read(pm660_regmap, REG_ICL_STATUS, &act);
	return sysfs_emit(buf, "cfg=%u active=%u\n",
			  (cfg & 0xff) * ICL_STEP_MA,
			  (act & 0xff) * ICL_STEP_MA);
}

static ssize_t input_current_ma_store(struct kobject *kobj,
				      struct kobj_attribute *attr,
				      const char *buf, size_t count)
{
	unsigned int ma, raw;
	int ret;

	ret = kstrtouint(buf, 10, &ma);
	if (ret)
		return ret;
	if (ma < 300 || ma > 2000)
		return -EINVAL;

	raw = ma / ICL_STEP_MA;
	ret = regmap_write(pm660_regmap, REG_USBIN_CURRENT_LIMIT_CFG, raw);
	if (ret)
		return ret;

	/* Enable High-Current Mode when requesting > 500 mA */
	ret = regmap_update_bits(pm660_regmap, REG_USBIN_ICL_OPTIONS,
				 USBIN_MODE_CHG_BIT | USB51_MODE_BIT,
				 (ma > 500) ? (USBIN_MODE_CHG_BIT | USB51_MODE_BIT)
					    : USB51_MODE_BIT);
	return ret ? ret : count;
}

static ssize_t status_show(struct kobject *kobj,
			   struct kobj_attribute *attr, char *buf)
{
	unsigned int st1 = 0, st2 = 0, cmd = 0, cfg2 = 0, fv = 0, susp = 0, icl = 0;
	unsigned int fv_mv;

	regmap_read(pm660_regmap, REG_CHGR_STATUS_1, &st1);
	regmap_read(pm660_regmap, REG_CHGR_STATUS_2, &st2);
	regmap_read(pm660_regmap, REG_CHARGING_ENABLE_CMD, &cmd);
	regmap_read(pm660_regmap, REG_CHGR_CFG2, &cfg2);
	regmap_read(pm660_regmap, REG_FLOAT_VOLTAGE_CFG, &fv);
	regmap_read(pm660_regmap, REG_USBIN_CMD_IL, &susp);
	regmap_read(pm660_regmap, REG_ICL_STATUS, &icl);
	fv_mv = (FV_MIN_UV + (fv & 0x7f) * FV_STEP_UV) / 1000;

	return sysfs_emit(buf,
		"state=%s charging_enable=%u usbin_suspend=%u float_mv=%u icl_ma=%u raw(st1=0x%02x st2=0x%02x cmd=0x%02x fv=0x%02x il=0x%02x)\n",
		chg_states[st1 & 0x7],
		!!(cmd & CHARGING_ENABLE_BIT),
		!!(susp & USBIN_SUSPEND_BIT),
		fv_mv, (icl & 0xff) * ICL_STEP_MA,
		st1, st2, cmd, fv, susp);
}

static struct kobj_attribute attr_charging_enable = __ATTR_RW(charging_enable);
static struct kobj_attribute attr_usbin_suspend = __ATTR_RW(usbin_suspend);
static struct kobj_attribute attr_float_voltage_mv = __ATTR_RW(float_voltage_mv);
static struct kobj_attribute attr_input_current_ma = __ATTR_RW(input_current_ma);
static struct kobj_attribute attr_status = __ATTR_RO(status);

static struct attribute *x23_attrs[] = {
	&attr_charging_enable.attr,
	&attr_usbin_suspend.attr,
	&attr_float_voltage_mv.attr,
	&attr_input_current_ma.attr,
	&attr_status.attr,
	NULL,
};

static const struct attribute_group x23_attr_group = {
	.attrs = x23_attrs,
};

static int __init x23_pm660_ctrl_init(void)
{
	struct device_node *np;
	int ret;

	np = of_find_compatible_node(NULL, NULL, "qcom,pm660-charger");
	if (!np) {
		pr_err("x23_pm660_ctrl: qcom,pm660-charger node not found\n");
		return -ENODEV;
	}

	chg_pdev = of_find_device_by_node(np);
	of_node_put(np);
	if (!chg_pdev || !chg_pdev->dev.parent) {
		pr_err("x23_pm660_ctrl: charger device not found\n");
		if (chg_pdev)
			put_device(&chg_pdev->dev);
		return -ENODEV;
	}

	pm660_regmap = dev_get_regmap(chg_pdev->dev.parent, NULL);
	if (!pm660_regmap) {
		pr_err("x23_pm660_ctrl: parent regmap not found\n");
		put_device(&chg_pdev->dev);
		return -ENODEV;
	}

	x23_kobj = kobject_create_and_add("x23_pm660", kernel_kobj);
	if (!x23_kobj) {
		put_device(&chg_pdev->dev);
		return -ENOMEM;
	}

	ret = sysfs_create_group(x23_kobj, &x23_attr_group);
	if (ret) {
		kobject_put(x23_kobj);
		put_device(&chg_pdev->dev);
		return ret;
	}

	pr_info("x23_pm660_ctrl: loaded (/sys/kernel/x23_pm660/)\n");
	return 0;
}

static void __exit x23_pm660_ctrl_exit(void)
{
	sysfs_remove_group(x23_kobj, &x23_attr_group);
	kobject_put(x23_kobj);
	put_device(&chg_pdev->dev);
}

module_init(x23_pm660_ctrl_init);
module_exit(x23_pm660_ctrl_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("vivo X23 PM660 SMB2 Hardware Passthrough & Battery Protection");
