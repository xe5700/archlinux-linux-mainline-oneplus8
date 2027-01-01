// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2024, Teguh Sobirin <teguh@sobir.in>.
 *
 * This driver is for the switch-mode battery charger power delivery
 * and boost hardware found in pm8150b and related PMICs.
 * This work based on pmi8998 charger driver by 
 * Caleb Connolly <caleb.connolly@linaro.org>
 * Should be merged with the existing charger driver in the future.
 */

#include <linux/bits.h>
#include <linux/devm-helpers.h>
#include <linux/iio/consumer.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/minmax.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/pm_wakeirq.h>
#include <linux/of.h>
#include <linux/power_supply.h>
#include <linux/regmap.h>
#include <linux/string.h>
#include <linux/types.h>
#include <linux/workqueue.h>

/* clang-format off */
#define BATTERY_CHARGER_STATUS_1			0x06
#define ICL_INCR_REQ_FOR_PRECHG_BIT			BIT(7)
#define ZERO_CHARGE_CURRENT_BIT				BIT(6)
#define STEP_CHARGING_STATUS_SHIFT			3
#define STEP_CHARGING_STATUS_MASK			GENMASK(5, 3)
#define BATTERY_CHARGER_STATUS_MASK			GENMASK(2, 0)

#define BATTERY_CHARGER_STATUS_2			0x07
#define DROP_IN_BATTERY_VOLTAGE_REFERENCE_BIT		BIT(7)
#define VBATT_LTET_RECHARGE_BIT				BIT(6)
#define VBATT_GTET_INHIBIT_BIT				BIT(5)
#define VBATT_GTET_FLOAT_VOLTAGE_BIT			BIT(4)
#define BATT_GT_FULL_ON_BIT				BIT(3)
#define CHARGER_ERROR_STATUS_SFT_EXPIRE_BIT		BIT(2)
#define CHARGER_ERROR_STATUS_BAT_OV_BIT			BIT(1)
#define CHARGER_ERROR_STATUS_BAT_TERM_MISSING_BIT	BIT(0)

#define BATTERY_CHARGER_STATUS_4		0x0A
#define CHARGE_CURRENT_REFERENCE_MASK		GENMASK(7, 0)

#define BATTERY_CHARGER_STATUS_7_REG		0x0D
#define BAT_TEMP_STATUS_SOFT_LIMIT_MASK		GENMASK(5, 4)
#define BAT_TEMP_STATUS_HOT_SOFT_BIT		BIT(5)
#define BAT_TEMP_STATUS_COLD_SOFT_BIT		BIT(4)
#define BAT_TEMP_STATUS_HARD_LIMIT_MASK		GENMASK(3, 2)
#define BAT_TEMP_STATUS_TOO_HOT_BIT		BIT(3)
#define BAT_TEMP_STATUS_TOO_COLD_BIT		BIT(2)
#define BAT_TEMP_STATUS_TOO_HOT_AFP_BIT		BIT(1)
#define BAT_TEMP_STATUS_TOO_COLD_AFP_BIT	BIT(0)

#define CHARGING_ENABLE_CMD			0x42
#define CHARGING_ENABLE_CMD_BIT			BIT(0)
#define CHARGING_ENABLE_POF_BIT			BIT(1)

#define CHGR_CFG2				0x51
#define EN_FAVOR_IN_BIT				BIT(5)
#define BAT_OV_ECC_BIT				BIT(4)
#define I_TERM_BIT				BIT(3)
#define AUTO_RECHG_BIT				BIT(2)
#define SOC_BASED_RECHG_BIT			BIT(1)
#define CHARGER_INHIBIT_BIT			BIT(0)

#define PRE_CHARGE_CURRENT_CFG			0x60
#define PRE_CHARGE_CURRENT_SETTING_MASK		GENMASK(2, 0)

#define FAST_CHARGE_CURRENT_CFG			0x61
#define FAST_CHARGE_CURRENT_SETTING_MASK	GENMASK(7, 0)
/* The vendor tops out the fast charge current configuration at 8A. */
#define FAST_CHARGE_CURRENT_MAX_UA		8000000

#define FLOAT_VOLTAGE_CFG			0x70
#define FLOAT_VOLTAGE_SETTING_MASK		GENMASK(7, 0)

#define CHARGE_RCHG_SOC_THRESHOLD_CFG_REG	0x7D
#define CHARGE_RCHG_SOC_THRESHOLD_CFG_MASK	GENMASK(7, 0)

#define ICL_STATUS				0x107
#define ICL_INPUT_CURRENT_LIMIT_MASK		GENMASK(7, 0)

#define AICL_ICL_STATUS				0x108
#define AICL_INPUT_CURRENT_LIMIT_MASK		GENMASK(7, 0)

#define POWER_PATH_STATUS				0x10B
#define P_PATH_INPUT_SS_DONE_BIT			BIT(7)
#define P_PATH_USBIN_SUSPEND_STS_BIT			BIT(6)
#define P_PATH_DCIN_SUSPEND_STS_BIT			BIT(5)
#define P_PATH_USE_USBIN_BIT				BIT(4)
#define P_PATH_USE_DCIN_BIT				BIT(3)
#define P_PATH_POWER_PATH_MASK				GENMASK(2, 1)
#define P_PATH_VALID_INPUT_POWER_SOURCE_STS_BIT		BIT(0)

#define OTG_CFG					0x153
#define OTG_RESERVED_BIT			BIT(7)
#define FAST_ROLE_SWAP_START_OPTION_BIT		BIT(6)
#define DIS_OTG_ON_TSD_BIT			BIT(5)
#define OTG_CFG_4_BIT				BIT(4)
#define EN_SOC_BASED_OTG_UVLO_BIT		BIT(3)
#define ENABLE_OTG_IN_DEBUG_MODE_BIT		BIT(2)
#define OTG_EN_SRC_CFG_BIT			BIT(1)
#define OTG_HICCUP_CNTR_RST_TIMER_SEL_BIT	BIT(0)

#define APSD_STATUS				0x307
#define APSD_STATUS_7_BIT			BIT(7)
#define HVDCP_CHECK_TIMEOUT_BIT			BIT(6)
#define SLOW_PLUGIN_TIMEOUT_BIT			BIT(5)
#define ENUMERATION_DONE_BIT			BIT(4)
#define VADP_CHANGE_DONE_AFTER_AUTH_BIT		BIT(3)
#define QC_AUTH_DONE_STATUS_BIT			BIT(2)
#define QC_CHARGER_BIT				BIT(1)
#define APSD_DTC_STATUS_DONE_BIT		BIT(0)

#define APSD_RESULT_STATUS			0x308
#define APSD_RESULT_STATUS_7_BIT		BIT(7)
#define APSD_RESULT_STATUS_MASK			GENMASK(6, 0)
#define QC_3P0_BIT				BIT(6)
#define QC_2P0_BIT				BIT(5)
#define FLOAT_CHARGER_BIT			BIT(4)
#define DCP_CHARGER_BIT				BIT(3)
#define CDP_CHARGER_BIT				BIT(2)
#define OCP_CHARGER_BIT				BIT(1)
#define SDP_CHARGER_BIT				BIT(0)

#define USBIN_INT_RT_STS_OFFSET			0x310
#define USBIN_PLUGIN_RT_STS_BIT			BIT(4)

#define USBIN_CMD_IL				0x340
#define USBIN_SUSPEND_BIT			BIT(0)

#define CMD_APSD				0x341
#define APSD_RERUN_BIT				BIT(0)

#define TYPE_C_CFG				0x358
#define BC1P2_START_ON_CC_BIT			BIT(7)

#define HVDCP_PULSE_COUNT_MAX			0x35b
#define HVDCP_PULSE_COUNT_MAX_QC2_MASK		GENMASK(7, 6)

#define USBIN_ADAPTER_ALLOW_CFG			0x360
#define USBIN_ADAPTER_ALLOW_MASK		GENMASK(3, 0)

#define USBIN_OPTIONS_1_CFG			0x362
#define HVDCP_AUTH_ALG_EN_CFG_BIT		BIT(6)
#define HVDCP_AUTONOMOUS_MODE_EN_CFG_BIT	BIT(5)
#define BC1P2_SRC_DETECT_BIT			BIT(3)
#define HVDCP_EN_BIT				BIT(2)
#define HVDCP_NO_AUTH_QC3_CFG_BIT		BIT(1)

#define USBIN_LOAD_CFG				0x365
#define ICL_OVERRIDE_AFTER_APSD_BIT		BIT(4)
#define USBIN_AICL_STEP_TIMING_SEL_MASK		GENMASK(3, 2)
#define USBIN_IN_COLLAPSE_GF_SEL_MASK		GENMASK(1, 0)

#define USBIN_ICL_OPTIONS			0x366
#define CFG_USB3P0_SEL_BIT			BIT(2)
#define USB51_MODE_BIT				BIT(1)
#define USBIN_MODE_CHG_BIT			BIT(0)

#define USBIN_CURRENT_LIMIT_CFG			0x370
#define USBIN_CURRENT_LIMIT_MASK		GENMASK(7, 0)

#define USBIN_AICL_OPTIONS_CFG			0x380
#define SUSPEND_ON_COLLAPSE_USBIN_BIT		BIT(7)
#define USBIN_AICL_PERIODIC_RERUN_EN_BIT	BIT(4)
#define USBIN_AICL_ADC_EN_BIT			BIT(3)
#define USBIN_AICL_EN_BIT			BIT(2)

#define USBIN_5V_AICL_THRESHOLD_CFG		0x381
#define USBIN_5V_AICL_THRESHOLD_CFG_MASK	GENMASK(2, 0)

#define USBIN_CONT_AICL_THRESHOLD_CFG		0x384
#define USBIN_CONT_AICL_THRESHOLD_CFG_MASK	GENMASK(5, 0)

#define DCIN_CMD_IL				0x440
#define DCIN_SUSPEND_BIT			BIT(0)

#define TYPE_C_SNK_STATUS			0x506
#define DETECTED_SRC_TYPE_MASK			GENMASK(6, 0)
#define SNK_RP_STD_DAM_BIT			BIT(6)
#define SNK_RP_1P5_DAM_BIT			BIT(5)
#define SNK_RP_3P0_DAM_BIT			BIT(4)
#define SNK_DAM_MASK				GENMASK(6, 4)
#define SNK_DAM_500MA_BIT			BIT(6)
#define SNK_DAM_1500MA_BIT			BIT(5)
#define SNK_DAM_3000MA_BIT			BIT(4)
#define SNK_RP_STD_BIT				BIT(3)
#define SNK_RP_1P5_BIT				BIT(2)
#define SNK_RP_3P0_BIT				BIT(1)
#define SNK_RP_SHORT_BIT			BIT(0)

#define TYPE_C_MODE_CFG				0x544
#define TYPEC_TRY_MODE_MASK			GENMASK(4, 3)
#define EN_TRY_SNK_BIT				BIT(4)
#define EN_TRY_SRC_BIT				BIT(3)
#define TYPEC_POWER_ROLE_CMD_MASK		GENMASK(2, 0)
#define EN_SRC_ONLY_BIT				BIT(2)
#define EN_SNK_ONLY_BIT				BIT(1)
#define TYPEC_DISABLE_CMD_BIT			BIT(0)

#define TYPEC_TYPE_C_VCONN_CONTROL		0x546
#define VCONN_EN_ORIENTATION_BIT		BIT(2)
#define VCONN_EN_VALUE_BIT			BIT(1)
#define VCONN_EN_SRC_BIT			BIT(0)

#define TYPE_C_DEBUG_ACCESS_SINK		0x54a
#define TYPEC_DEBUG_ACCESS_SINK_MASK		GENMASK(4, 0)

#define DEBUG_ACCESS_SRC_CFG			0x54C
#define EN_UNORIENTED_DEBUG_ACCESS_SRC_BIT	BIT(0)

#define TYPE_C_EXIT_STATE_CFG			0x550
#define BYPASS_VSAFE0V_DURING_ROLE_SWAP_BIT	BIT(3)
#define SEL_SRC_UPPER_REF_BIT			BIT(2)
#define EXIT_SNK_BASED_ON_CC_BIT		BIT(0)

#define TYPE_C_INTERRUPT_EN_CFG_1			0x55e
#define TYPEC_LEGACY_CABLE_INT_EN_BIT			BIT(7)
#define TYPEC_NONCOMPLIANT_LEGACY_CABLE_INT_EN_BIT	BIT(6)
#define TYPEC_TRYSOURCE_DETECT_INT_EN_BIT		BIT(5)
#define TYPEC_TRYSINK_DETECT_INT_EN_BIT			BIT(4)
#define TYPEC_CCOUT_DETACH_INT_EN_BIT			BIT(3)
#define TYPEC_CCOUT_ATTACH_INT_EN_BIT			BIT(2)
#define TYPEC_VBUS_DEASSERT_INT_EN_BIT			BIT(1)
#define TYPEC_VBUS_ASSERT_INT_EN_BIT			BIT(0)

#define BARK_BITE_WDOG_PET			0x643
#define BARK_BITE_WDOG_PET_BIT			BIT(0)

#define CMD_AICL				0x644
#define RERUN_AICL_BIT				BIT(0)

#define WD_CFG					0x651
#define WATCHDOG_TRIGGER_AFP_EN_BIT		BIT(7)
#define BARK_WDOG_INT_EN_BIT			BIT(6)
#define BITE_WDOG_INT_EN_BIT			BIT(5)
#define SFT_AFTER_WDOG_IRQ_MASK			GENMASK(4, 3)
#define WDOG_IRQ_SFT_BIT			BIT(2)
#define WDOG_TIMER_EN_ON_PLUGIN_BIT		BIT(1)
#define WDOG_TIMER_EN_BIT			BIT(0)

#define SNARL_BARK_BITE_WD_CFG			0x653
#define BITE_WDOG_DISABLE_CHARGING_CFG_BIT	BIT(7)
#define SNARL_WDOG_TIMEOUT_MASK			GENMASK(6, 4)
#define BARK_WDOG_TIMEOUT_MASK			GENMASK(3, 2)
#define BITE_WDOG_TIMEOUT_MASK			GENMASK(1, 0)

#define AICL_RERUN_TIME_CFG			0x661
#define AICL_RERUN_TIME_MASK			GENMASK(1, 0)

#define SDP_CURRENT_UA			500000
#define CDP_CURRENT_UA			1500000
#define DCP_CURRENT_UA			1500000
#define USB_100MA_UA			100000
#define USBIN_25MA_UA			25000
#define CURRENT_MAX_UA			DCP_CURRENT_UA
#define ICL_MAX_UA			5000000

/* Attempts to get a charger type result before staying at SDP_CURRENT_UA */
#define APSD_MAX_RETRIES		5

/* pmi8150b registers represent current in increments of 1/40th of an amp */
#define CURRENT_SCALE_FACTOR		50000

/* PM8150B float voltage steps: 3.6V + n * 10mV, up to 4.79V */
#define SMB5_FLOAT_VOLTAGE_MIN_UV	3600000
#define SMB5_FLOAT_VOLTAGE_MAX_UV	4790000
#define SMB5_FLOAT_VOLTAGE_STEP_UV	10000

/* tcpm registers its source power supply with this prefix. */
#define TCPM_PSY_PREFIX				"tcpm-source-psy-"

/* PM8150B USB input current ADC: 0.2V/A in buck mode -> x5 */
#define USBIN_CURRENT_SCALE		5

/* clang-format on */
#define SMB5_OV_BIT			CHARGER_ERROR_STATUS_BAT_OV_BIT

/* SMB5 BATTERY_CHARGER_STATUS_1 encoding (INHIBIT first) */
enum charger_status {
	INHIBIT_CHARGE = 0,
	TRICKLE_CHARGE,
	PRE_CHARGE,
	FULLON_CHARGE,
	TAPER_CHARGE,
	TERMINATE_CHARGE,
	PAUSE_CHARGE,
	DISABLE_CHARGE,
};

struct smb5_register {
	u16 addr;
	u8 mask;
	u8 val;
};

/**
 * struct smb5_chip - smb5 chip structure
 * @dev:		Device reference for power_supply
 * @name:		The platform device name
 * @base:		Base address for smb5 registers
 * @regmap:		Register map
 * @batt_info:		Battery data from DT
 * @status_change_work: Worker to handle plug/unplug events
 * @cable_irq:		USB plugin IRQ
 * @wakeup_enabled:	If the cable IRQ will cause a wakeup
 * @usb_in_i_chan:	USB_IN current measurement channel
 * @usb_in_v_chan:	USB_IN voltage measurement channel
 * @chg_psy:		Charger power supply instance
 */
struct smb5_chip {
	struct device *dev;
	const char *name;
	unsigned int base;
	struct regmap *regmap;

	struct delayed_work status_change_work;
	struct notifier_block psy_nb;
	char tcpm_psy_name[64];

	int cable_irq;
	bool wakeup_enabled;

	u8 initial_usb_suspend;
	u8 initial_charge_enable;
	u8 tcpm_scan_retries;
	/* APSD retries since the last plug event */
	unsigned int apsd_retries;

	struct iio_channel *usb_in_i_chan;
	struct iio_channel *usb_in_v_chan;

	struct power_supply *chg_psy;
};

static enum power_supply_property smb5_properties[] = {
	POWER_SUPPLY_PROP_MANUFACTURER,
	POWER_SUPPLY_PROP_MODEL_NAME,
	POWER_SUPPLY_PROP_CURRENT_MAX,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_USB_TYPE,
	POWER_SUPPLY_PROP_CHARGING_ENABLED,
};

static int smb5_get_prop_usb_present(struct smb5_chip *chip, int *val)
{
	unsigned int stat;
	int rc;

	rc = regmap_read(chip->regmap, chip->base + USBIN_INT_RT_STS_OFFSET,
			 &stat);
	if (rc < 0) {
		dev_err(chip->dev, "Couldn't read USBIN_RT_STS rc=%d\n", rc);
		return rc;
	}

	*val = (stat & USBIN_PLUGIN_RT_STS_BIT) ? 1 : 0;
	return 0;
}

static int smb5_get_prop_usb_online(struct smb5_chip *chip, int *val)
{
	unsigned int stat;
	int rc;

	rc = regmap_read(chip->regmap, chip->base + POWER_PATH_STATUS, &stat);
	if (rc < 0) {
		dev_err(chip->dev, "Couldn't read power path status: %d\n", rc);
		return rc;
	}

	*val = (stat & P_PATH_USE_USBIN_BIT) &&
	       (stat & P_PATH_VALID_INPUT_POWER_SOURCE_STS_BIT);
	return 0;
}

/*
 * Qualcomm "automatic power source detection" aka APSD
 * tells us what type of charger we're connected to.
 */
static int smb5_apsd_get_charger_type(struct smb5_chip *chip, int *val)
{
	unsigned int apsd_stat, stat;
	int usb_online = 0;
	int rc;

	rc = smb5_get_prop_usb_online(chip, &usb_online);
	if (!usb_online) {
		*val = POWER_SUPPLY_USB_TYPE_UNKNOWN;
		return rc;
	}

	rc = regmap_read(chip->regmap, chip->base + APSD_STATUS, &apsd_stat);
	if (rc < 0) {
		dev_err(chip->dev, "Failed to read apsd status, rc = %d", rc);
		return rc;
	}
	if (!(apsd_stat & APSD_DTC_STATUS_DONE_BIT)) {
		// Remove aspd not ready message.
		// dev_err(chip->dev, "Apsd not ready");
		return -EAGAIN;
	}

	rc = regmap_read(chip->regmap, chip->base + APSD_RESULT_STATUS, &stat);
	if (rc < 0) {
		dev_err(chip->dev, "Failed to read apsd result, rc = %d", rc);
		return rc;
	}

	stat &= APSD_RESULT_STATUS_MASK;

	if (stat & CDP_CHARGER_BIT){
		*val = POWER_SUPPLY_USB_TYPE_CDP;
	} else if (stat & DCP_CHARGER_BIT){
		*val = POWER_SUPPLY_USB_TYPE_DCP;
	} else if (stat & QC_2P0_BIT){
		*val = POWER_SUPPLY_USB_TYPE_DCP;
	} else if (stat & QC_3P0_BIT){
		*val = POWER_SUPPLY_USB_TYPE_DCP;
	} else if (stat & SDP_CHARGER_BIT) {
		*val = POWER_SUPPLY_USB_TYPE_SDP;
	} else {
		/*
		 * OCP or FLOAT. When plugged in at runtime, a computer is
		 * reported as either one and a wall charger as OCP as well,
		 * so this does not tell how much the source can supply.
		 */
		*val = POWER_SUPPLY_USB_TYPE_UNKNOWN;
	}

	return 0;
}

static int smb5_get_prop_charging_enabled(struct smb5_chip *chip, int *val)
{
	unsigned int charging_enabled;
	int rc = regmap_read(chip->regmap, chip->base + CHARGING_ENABLE_CMD, &charging_enabled);
	if (rc < 0) {
		dev_err(chip->dev, "Failed to read charging enabled status, rc = %d", rc);
		return rc;
	}
	*val = charging_enabled & CHARGING_ENABLE_CMD_BIT ? 1 : 0;
	return 0;
}

static int smb5_get_prop_status(struct smb5_chip *chip, int *val)
{
	unsigned int stat1, stat2;
	int usb_online = 0;
	int rc;

	rc = smb5_get_prop_usb_online(chip, &usb_online);
	if (rc < 0)
		return rc;

	if (!usb_online) {
		*val = POWER_SUPPLY_STATUS_DISCHARGING;
		return 0;
	}

	rc = regmap_read(chip->regmap,
			 chip->base + BATTERY_CHARGER_STATUS_1, &stat1);
	if (rc < 0) {
		dev_err(chip->dev, "Failed to read charging status ret=%d\n",
			rc);
		return rc;
	}

	rc = regmap_read(chip->regmap,
			 chip->base + BATTERY_CHARGER_STATUS_2, &stat2);
	if (rc < 0) {
		dev_err(chip->dev, "Failed to read charger status 2 ret=%d\n",
			rc);
		return rc;
	}

	/* SMB5 reports battery OV in STATUS_2 BIT(1). */
	if (stat2 & SMB5_OV_BIT)
		*val = POWER_SUPPLY_STATUS_NOT_CHARGING;
	else if (stat1 & BATTERY_CHARGER_STATUS_MASK) {
		switch (stat1 & BATTERY_CHARGER_STATUS_MASK) {
		case TRICKLE_CHARGE:
		case PRE_CHARGE:
		case FULLON_CHARGE:
		case TAPER_CHARGE:
			*val = POWER_SUPPLY_STATUS_CHARGING;
			break;
		case TERMINATE_CHARGE:
		case INHIBIT_CHARGE:
			*val = POWER_SUPPLY_STATUS_FULL;
			break;
		case PAUSE_CHARGE:
		case DISABLE_CHARGE:
			*val = POWER_SUPPLY_STATUS_NOT_CHARGING;
			break;
		default:
			*val = POWER_SUPPLY_STATUS_UNKNOWN;
			break;
		}
	} else {
		*val = POWER_SUPPLY_STATUS_UNKNOWN;
	}

	return 0;
}

static inline int smb5_get_current_limit(struct smb5_chip *chip,
					 unsigned int *val)
{
	int rc = regmap_read(chip->regmap, chip->base + AICL_ICL_STATUS, val);

	if (rc >= 0)
		*val = (*val & AICL_INPUT_CURRENT_LIMIT_MASK) *
			CURRENT_SCALE_FACTOR;
	return rc;
}

static int smb5_set_current_limit(struct smb5_chip *chip, unsigned int val)
{
	unsigned char val_raw;

	if (val > ICL_MAX_UA) {
		dev_err(chip->dev,
			"Can't set current limit higher than %uuA", ICL_MAX_UA);
		return -EINVAL;
	}
	val_raw = val / CURRENT_SCALE_FACTOR;

	return regmap_update_bits(chip->regmap,
				  chip->base + USBIN_CURRENT_LIMIT_CFG,
				  USBIN_CURRENT_LIMIT_MASK, val_raw);
}

static int smb5_set_usb_suspend(struct smb5_chip *chip, bool suspend)
{
	return regmap_update_bits(chip->regmap, chip->base + USBIN_CMD_IL,
				  USBIN_SUSPEND_BIT,
				  suspend ? USBIN_SUSPEND_BIT : 0);
}

static int smb5_icl_override(struct smb5_chip *chip, bool override)
{
	int rc;

	rc = regmap_update_bits(chip->regmap, chip->base + USBIN_LOAD_CFG,
				ICL_OVERRIDE_AFTER_APSD_BIT,
				override ? ICL_OVERRIDE_AFTER_APSD_BIT : 0);
	if (rc < 0)
		dev_err(chip->dev, "Couldn't set ICL override rc=%d\n", rc);

	return rc;
}

/*
 * In SDP mode the charger derives the limit from option bits instead of
 * USBIN_CURRENT_LIMIT_CFG. Only discrete USB-spec values are supported.
 */
static int smb5_set_sdp_current(struct smb5_chip *chip, int icl_ua)
{
	unsigned int options;

	switch (icl_ua) {
	case USB_100MA_UA:
		options = 0;
		break;
	case 150000:
		options = CFG_USB3P0_SEL_BIT;
		break;
	case SDP_CURRENT_UA:
		options = USB51_MODE_BIT;
		break;
	case 900000:
		options = CFG_USB3P0_SEL_BIT | USB51_MODE_BIT;
		break;
	default:
		dev_err(chip->dev, "unsupported SDP ICL %d uA\n", icl_ua);
		return -EINVAL;
	}

	return regmap_update_bits(chip->regmap, chip->base + USBIN_ICL_OPTIONS,
				  CFG_USB3P0_SEL_BIT | USB51_MODE_BIT, options);
}

/*
 * Program the USB input current limit following the vendor sequencing:
 * very low limits suspend the input, SDP limits use the option bits, and
 * everything else switches to software-controlled HC mode where the ICL
 * register becomes authoritative once the APSD override bit is set.
 */
static int smb5_set_icl_current(struct smb5_chip *chip, int icl_ua,
				bool sdp_mode)
{
	bool hc_mode;
	int rc;

	if (icl_ua < 0 || icl_ua > ICL_MAX_UA)
		return -EINVAL;

	if (icl_ua <= USBIN_25MA_UA)
		return smb5_set_usb_suspend(chip, true);

	if (sdp_mode && icl_ua <= 900000 &&
	    (icl_ua == USB_100MA_UA || icl_ua == 150000 ||
	     icl_ua == SDP_CURRENT_UA || icl_ua == 900000)) {
		rc = smb5_set_sdp_current(chip, icl_ua);
		if (rc < 0)
			return rc;
		hc_mode = false;
	} else {
		/* Drop to SDP 100mA before touching the HC register. */
		rc = smb5_set_sdp_current(chip, USB_100MA_UA);
		if (rc < 0)
			return rc;
		rc = smb5_set_current_limit(chip, icl_ua);
		if (rc < 0)
			return rc;
		hc_mode = true;
	}

	rc = regmap_update_bits(chip->regmap, chip->base + USBIN_ICL_OPTIONS,
				USBIN_MODE_CHG_BIT,
				hc_mode ? USBIN_MODE_CHG_BIT : 0);
	if (rc < 0)
		return rc;

	rc = smb5_icl_override(chip, hc_mode);
	if (rc < 0)
		return rc;

	return smb5_set_usb_suspend(chip, false);
}

/*
 * Ask the charger to re-run AICL. AICL only converges onto the real input
 * capability once it has actually been started; after programming a new ICL
 * the stale result would otherwise stay latched in AICL_ICL_STATUS forever.
 * The rerun is asynchronous, so do not read the result back here.
 */
static void smb5_run_aicl(struct smb5_chip *chip)
{
	unsigned int power_path;
	int rc;

	rc = regmap_read(chip->regmap, chip->base + POWER_PATH_STATUS,
			 &power_path);
	if (rc < 0)
		return;

	/* AICL cannot run while the input is suspended. */
	if (power_path & P_PATH_USBIN_SUSPEND_STS_BIT)
		return;

	rc = regmap_update_bits(chip->regmap, chip->base + CMD_AICL,
				RERUN_AICL_BIT, RERUN_AICL_BIT);
	if (rc < 0)
		dev_err(chip->dev, "Couldn't rerun AICL rc=%d\n", rc);
	else
		dev_dbg(chip->dev, "AICL rerun requested\n");
}

static int smb5_set_prop_charging_enabled(struct smb5_chip *chip, unsigned int val)
{
	return regmap_update_bits(chip->regmap, chip->base + CHARGING_ENABLE_CMD,
					CHARGING_ENABLE_CMD_BIT, val ? CHARGING_ENABLE_CMD_BIT : 0);
}

static int smb5_tcpm_match(struct power_supply *psy, void *data)
{
	struct smb5_chip *chip = data;
	const char *prefix = TCPM_PSY_PREFIX;

	if (!strncmp(psy->desc->name, prefix, strlen(prefix))) {
		strscpy(chip->tcpm_psy_name, psy->desc->name,
			sizeof(chip->tcpm_psy_name));
		return 1;
	}
	return 0;
}

static int smb5_get_tcpm_info(struct smb5_chip *chip, bool *has_tcpm,
			      bool *online, int *current_ua)
{
	struct power_supply *psy;
	union power_supply_propval val;
	int rc;

	*has_tcpm = false;
	*online = false;
	*current_ua = 0;

	if (!chip->tcpm_psy_name[0])
		return 0;

	psy = power_supply_get_by_name(chip->tcpm_psy_name);
	if (!psy) {
		/* Source supply went away; rescan on the next event. */
		chip->tcpm_psy_name[0] = '\0';
		return 0;
	}

	*has_tcpm = true;
	rc = power_supply_get_property(psy, POWER_SUPPLY_PROP_ONLINE, &val);
	if (rc < 0) {
		dev_dbg(chip->dev, "failed to read tcpm online: %d\n", rc);
		goto out_put;
	}
	*online = !!val.intval;
	if (!*online)
		goto out_set;

	rc = power_supply_get_property(psy, POWER_SUPPLY_PROP_CURRENT_MAX,
				       &val);
	if (rc < 0) {
		dev_dbg(chip->dev, "failed to read tcpm current max: %d\n", rc);
		goto out_put;
	}
	*current_ua = val.intval;
out_set:
	rc = 0;
out_put:
	power_supply_put(psy);
	return rc;
}

static int smb5_psy_changed(struct notifier_block *nb, unsigned long evt,
			    void *data)
{
	struct smb5_chip *chip = container_of(nb, struct smb5_chip, psy_nb);
	struct power_supply *psy = data;
	const char *prefix = TCPM_PSY_PREFIX;

	if (!psy || evt != PSY_EVENT_PROP_CHANGED)
		return NOTIFY_OK;

	if (strncmp(psy->desc->name, prefix, strlen(prefix)))
		return NOTIFY_OK;

	strscpy(chip->tcpm_psy_name, psy->desc->name,
		sizeof(chip->tcpm_psy_name));
	schedule_delayed_work(&chip->status_change_work, 0);

	return NOTIFY_OK;
}

static void smb5_unreg_psy_notifier(void *data)
{
	struct smb5_chip *chip = data;

	power_supply_unreg_notifier(&chip->psy_nb);
}

static void smb5_status_change_work(struct work_struct *work)
{
	unsigned int current_ua;
	bool tcpm_online, has_tcpm, sdp_mode;
	int present, tcpm_ua;
	int charger_type;
	int count, rc, reset_rc;
	struct smb5_chip *chip;

	chip = container_of(work, struct smb5_chip, status_change_work.work);

	rc = smb5_get_prop_usb_present(chip, &present);
	if (rc < 0)
		return;

	if (!present) {
		smb5_set_usb_suspend(chip, true);
		return;
	}

	if (!chip->tcpm_psy_name[0])
		power_supply_for_each_psy(chip, smb5_tcpm_match);

	rc = smb5_get_tcpm_info(chip, &has_tcpm, &tcpm_online, &tcpm_ua);

	if (has_tcpm && rc == 0) {
		chip->tcpm_scan_retries = 0;
		if (!tcpm_online || tcpm_ua <= 0) {
			/* No negotiated contract yet: keep the input off. */
			smb5_set_usb_suspend(chip, true);
			power_supply_changed(chip->chg_psy);
			return;
		}

		current_ua = min_t(unsigned int, tcpm_ua, ICL_MAX_UA);
		/* The ICL register has 50mA granularity; round down. */
		current_ua = (current_ua / CURRENT_SCALE_FACTOR) *
			     CURRENT_SCALE_FACTOR;

		sdp_mode = false;
		if (current_ua <= 900000 &&
		    !smb5_apsd_get_charger_type(chip, &charger_type) &&
		    charger_type == POWER_SUPPLY_USB_TYPE_SDP)
			sdp_mode = true;
	} else {
		/*
		 * TC PM may probe after us; retry the scan a few times so the
		 * negotiated current takes over once its psy appears.
		 */
		if (chip->tcpm_scan_retries < 5) {
			chip->tcpm_scan_retries++;
			schedule_delayed_work(&chip->status_change_work,
					      msecs_to_jiffies(1000));
		}

		/* No TC PM source supply: fall back to APSD detection. */
		for (count = 0; count < 3; count++) {
			dev_dbg(chip->dev, "get charger type retry %d\n", count);
			rc = smb5_apsd_get_charger_type(chip, &charger_type);
			if (rc != -EAGAIN)
				break;
			msleep(100);
		}

		if (rc < 0) {
			/*
			 * The limit register keeps the value of the previous
			 * source. Go back to the safe default until the new one
			 * has been identified.
			 */
			reset_rc = smb5_set_icl_current(chip, SDP_CURRENT_UA,
							true);
			if (reset_rc < 0)
				dev_err(chip->dev,
					"failed to reset input current: %d\n",
					reset_rc);

			if (rc != -EAGAIN) {
				dev_err(chip->dev,
					"get charger type failed: %d\n", rc);
				return;
			}

			if (chip->apsd_retries >= APSD_MAX_RETRIES) {
				dev_warn(chip->dev,
					 "charger detection did not finish, staying at %u mA\n",
					 SDP_CURRENT_UA / 1000);
				return;
			}

			/* Let a running detection finish before restarting it */
			if (chip->apsd_retries++)
				regmap_update_bits(chip->regmap,
						   chip->base + CMD_APSD,
						   APSD_RERUN_BIT,
						   APSD_RERUN_BIT);
			schedule_delayed_work(&chip->status_change_work,
					      msecs_to_jiffies(1000));
			return;
		}

		switch (charger_type) {
		case POWER_SUPPLY_USB_TYPE_CDP:
			current_ua = CDP_CURRENT_UA;
			sdp_mode = false;
			break;
		case POWER_SUPPLY_USB_TYPE_DCP:
			current_ua = DCP_CURRENT_UA;
			sdp_mode = false;
			break;
		case POWER_SUPPLY_USB_TYPE_SDP:
		default:
			current_ua = SDP_CURRENT_UA;
			sdp_mode = true;
			break;
		}
	}

	rc = smb5_set_icl_current(chip, current_ua, sdp_mode);
	if (rc < 0) {
		dev_err(chip->dev, "failed to set input current %uuA: %d\n",
			current_ua, rc);
		return;
	}

	if (!sdp_mode)
		smb5_run_aicl(chip);

	power_supply_changed(chip->chg_psy);
}

static int smb5_get_iio_chan(struct smb5_chip *chip, struct iio_channel *chan,
			     int *val)
{
	if (IS_ERR(chan)) {
		dev_err(chip->dev, "Failed to chan, err = %li", PTR_ERR(chan));
		return PTR_ERR(chan);
	}

	return iio_read_channel_processed(chan, val);
}

static int smb5_get_prop_current_now(struct smb5_chip *chip, int *val)
{
	s64 curr;
	int raw, rc;

	rc = smb5_get_iio_chan(chip, chip->usb_in_i_chan, &raw);
	if (rc < 0)
		return rc;

	curr = (s64)raw * USBIN_CURRENT_SCALE;
	if (curr < INT_MIN || curr > INT_MAX)
		return -ERANGE;

	*val = (int)curr;
	return 0;
}

static int smb5_get_prop_health(struct smb5_chip *chip, int *val)
{
	unsigned int stat;
	int rc;

	rc = regmap_read(chip->regmap, chip->base + BATTERY_CHARGER_STATUS_2,
			 &stat);
	if (rc < 0) {
		dev_err(chip->dev, "Couldn't read charger status rc=%d\n", rc);
		return rc;
	}

	/* SMB5 sets BAT_OV in STATUS_2 BIT(1). */
	if (stat & SMB5_OV_BIT) {
		*val = POWER_SUPPLY_HEALTH_OVERVOLTAGE;
		return 0;
	}

	rc = regmap_read(chip->regmap, chip->base + BATTERY_CHARGER_STATUS_7_REG,
			 &stat);
	if (rc < 0) {
		dev_err(chip->dev, "Couldn't read charger status 7 rc=%d\n", rc);
		return rc;
	}

	if (stat & BAT_TEMP_STATUS_TOO_COLD_BIT)
		*val = POWER_SUPPLY_HEALTH_COLD;
	else if (stat & BAT_TEMP_STATUS_TOO_HOT_BIT)
		*val = POWER_SUPPLY_HEALTH_OVERHEAT;
	else if (stat & BAT_TEMP_STATUS_COLD_SOFT_BIT)
		*val = POWER_SUPPLY_HEALTH_COOL;
	else if (stat & BAT_TEMP_STATUS_HOT_SOFT_BIT)
		*val = POWER_SUPPLY_HEALTH_WARM;
	else
		*val = POWER_SUPPLY_HEALTH_GOOD;

	return 0;
}

static int smb5_get_property(struct power_supply *psy,
			     enum power_supply_property psp,
			     union power_supply_propval *val)
{
	struct smb5_chip *chip = power_supply_get_drvdata(psy);
	int rc;

	switch (psp) {
	case POWER_SUPPLY_PROP_MANUFACTURER:
		val->strval = "Qualcomm";
		return 0;
	case POWER_SUPPLY_PROP_MODEL_NAME:
		val->strval = chip->name;
		return 0;
	case POWER_SUPPLY_PROP_CURRENT_MAX:
		return smb5_get_current_limit(chip, &val->intval);
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		return smb5_get_prop_current_now(chip, &val->intval);
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		return smb5_get_iio_chan(chip, chip->usb_in_v_chan,
					 &val->intval);
	case POWER_SUPPLY_PROP_ONLINE:
		return smb5_get_prop_usb_online(chip, &val->intval);
	case POWER_SUPPLY_PROP_STATUS:
		return smb5_get_prop_status(chip, &val->intval);
	case POWER_SUPPLY_PROP_HEALTH:
		return smb5_get_prop_health(chip, &val->intval);
	case POWER_SUPPLY_PROP_USB_TYPE:
		rc = smb5_apsd_get_charger_type(chip, &val->intval);
		if (rc == -EAGAIN) {
			/* An error would suppress the whole uevent */
			val->intval = POWER_SUPPLY_USB_TYPE_UNKNOWN;
			return 0;
		}
		return rc;
	case POWER_SUPPLY_PROP_CHARGING_ENABLED:
		return smb5_get_prop_charging_enabled(chip, &val->intval);
	default:
		dev_err(chip->dev, "invalid property: %d\n", psp);
		return -EINVAL;
	}
}

static int smb5_set_property(struct power_supply *psy,
			     enum power_supply_property psp,
			     const union power_supply_propval *val)
{
	struct smb5_chip *chip = power_supply_get_drvdata(psy);

	switch (psp) {
	case POWER_SUPPLY_PROP_CURRENT_MAX:
		return smb5_set_icl_current(chip, val->intval, false);
	case POWER_SUPPLY_PROP_CHARGING_ENABLED:
		return smb5_set_prop_charging_enabled(chip, val->intval);
	default:
		dev_err(chip->dev, "No setter for property: %d\n", psp);
		return -EINVAL;
	}
}

static int smb5_property_is_writable(struct power_supply *psy,
				     enum power_supply_property psp)
{
	switch (psp) {
	case POWER_SUPPLY_PROP_CURRENT_MAX:
	case POWER_SUPPLY_PROP_CHARGING_ENABLED:
		return 1;
	default:
		return 0;
	}
}

static irqreturn_t smb5_handle_batt_overvoltage(int irq, void *data)
{
	struct smb5_chip *chip = data;
	unsigned int status;

	regmap_read(chip->regmap, chip->base + BATTERY_CHARGER_STATUS_2,
		    &status);

	if (status & CHARGER_ERROR_STATUS_BAT_OV_BIT) {
		/* The hardware stops charging automatically */
		dev_err(chip->dev, "battery overvoltage detected\n");
		power_supply_changed(chip->chg_psy);
	}

	return IRQ_HANDLED;
}

static irqreturn_t smb5_handle_usb_plugin(int irq, void *data)
{
	struct smb5_chip *chip = data;
	int rc;

	/*
	 * The limit register keeps the value of the previous source. Go back
	 * to the safe default until the new one has been identified.
	 */
	rc = smb5_set_icl_current(chip, SDP_CURRENT_UA, true);
	if (rc < 0)
		dev_err(chip->dev, "failed to reset input current: %d\n", rc);
	chip->apsd_retries = 0;

	power_supply_changed(chip->chg_psy);

	schedule_delayed_work(&chip->status_change_work,
			      msecs_to_jiffies(1500));

	return IRQ_HANDLED;
}

static irqreturn_t smb5_handle_usb_icl_change(int irq, void *data)
{
	struct smb5_chip *chip = data;

	power_supply_changed(chip->chg_psy);

	return IRQ_HANDLED;
}

static irqreturn_t smb5_handle_wdog_bark(int irq, void *data)
{
	struct smb5_chip *chip = data;
	int rc;

	power_supply_changed(chip->chg_psy);

	rc = regmap_write(chip->regmap, chip->base + BARK_BITE_WDOG_PET,
			  BARK_BITE_WDOG_PET_BIT);
	if (rc < 0)
		dev_err(chip->dev, "Couldn't pet the dog rc=%d\n", rc);

	return IRQ_HANDLED;
}

static int smb5_power_supply_init(struct power_supply *psy);

static const struct power_supply_desc smb5_psy_desc = {
	.name = "pm8150b_charger",
	.type = POWER_SUPPLY_TYPE_USB,
	.usb_types = BIT(POWER_SUPPLY_USB_TYPE_SDP) |
		     BIT(POWER_SUPPLY_USB_TYPE_CDP) |
		     BIT(POWER_SUPPLY_USB_TYPE_DCP) |
		     BIT(POWER_SUPPLY_USB_TYPE_UNKNOWN),
	.properties = smb5_properties,
	.num_properties = ARRAY_SIZE(smb5_properties),
	.get_property = smb5_get_property,
	.set_property = smb5_set_property,
	.property_is_writeable = smb5_property_is_writable,
	.init = smb5_power_supply_init,
};

static int smb5_power_supply_init(struct power_supply *psy)
{
	struct smb5_chip *chip = power_supply_get_drvdata(psy);
	struct power_supply_battery_info *batt_info;
	unsigned int fast_charge_current_sel;
	unsigned int float_voltage_sel;
	bool program_float_voltage = true;
	int fast_charge_current_ua;
	int float_voltage_uv;
	int rc;

	rc = power_supply_get_battery_info(psy, &batt_info);
	if (rc)
		return dev_err_probe(chip->dev, rc,
				     "Failed to get battery info\n");

	if (power_supply_battery_info_has_prop(batt_info,
					       POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE_MAX)) {
		float_voltage_uv = batt_info->constant_charge_voltage_max_uv;
	} else if (power_supply_battery_info_has_prop(batt_info,
						      POWER_SUPPLY_PROP_VOLTAGE_MAX_DESIGN)) {
		float_voltage_uv = batt_info->voltage_max_design_uv;
	} else {
		dev_warn(chip->dev,
			 "No battery float voltage; preserving hardware setting\n");
		program_float_voltage = false;
	}

	if (program_float_voltage) {
		if (float_voltage_uv < SMB5_FLOAT_VOLTAGE_MIN_UV ||
		    float_voltage_uv > SMB5_FLOAT_VOLTAGE_MAX_UV) {
			rc = dev_err_probe(chip->dev, -EINVAL,
					   "float voltage %d uV outside %u-%u uV\n",
					   float_voltage_uv,
					   SMB5_FLOAT_VOLTAGE_MIN_UV,
					   SMB5_FLOAT_VOLTAGE_MAX_UV);
			goto out_put_batt_info;
		}

		float_voltage_sel =
			(float_voltage_uv - SMB5_FLOAT_VOLTAGE_MIN_UV) /
			SMB5_FLOAT_VOLTAGE_STEP_UV;
		rc = regmap_update_bits(chip->regmap,
					chip->base + FLOAT_VOLTAGE_CFG,
					FLOAT_VOLTAGE_SETTING_MASK,
					float_voltage_sel);
		if (rc < 0) {
			rc = dev_err_probe(chip->dev, rc,
					   "could not set float voltage\n");
			goto out_put_batt_info;
		}
	}

	if (power_supply_battery_info_has_prop(batt_info,
					       POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT_MAX))
		fast_charge_current_ua = batt_info->constant_charge_current_max_ua;
	else
		fast_charge_current_ua = DCP_CURRENT_UA;

	if (fast_charge_current_ua < 0 ||
	    fast_charge_current_ua > FAST_CHARGE_CURRENT_MAX_UA) {
		rc = dev_err_probe(chip->dev, -EINVAL,
				   "fast charge current %d uA exceeds %u uA\n",
				   fast_charge_current_ua,
				   FAST_CHARGE_CURRENT_MAX_UA);
		goto out_put_batt_info;
	}

	fast_charge_current_sel = fast_charge_current_ua / CURRENT_SCALE_FACTOR;
	rc = regmap_update_bits(chip->regmap,
				chip->base + FAST_CHARGE_CURRENT_CFG,
				FAST_CHARGE_CURRENT_SETTING_MASK,
				fast_charge_current_sel);
	if (rc < 0) {
		rc = dev_err_probe(chip->dev, rc,
				   "could not set fast charge current\n");
		goto out_put_batt_info;
	}

	rc = smb5_set_icl_current(chip, SDP_CURRENT_UA, true);
	if (rc < 0) {
		rc = dev_err_probe(chip->dev, rc,
				   "could not set USB input current\n");
		goto out_put_batt_info;
	}

	if (program_float_voltage)
		dev_info(chip->dev,
			 "charge limits: float=%u uV fast=%u uA input=%u uA\n",
			 SMB5_FLOAT_VOLTAGE_MIN_UV +
			 float_voltage_sel * SMB5_FLOAT_VOLTAGE_STEP_UV,
			 fast_charge_current_sel * CURRENT_SCALE_FACTOR,
			 SDP_CURRENT_UA);
	else
		dev_info(chip->dev,
			 "charge limits: float=firmware fast=%u uA input=%u uA\n",
			 fast_charge_current_sel * CURRENT_SCALE_FACTOR,
			 SDP_CURRENT_UA);

	rc = 0;
out_put_batt_info:
	power_supply_put_battery_info(psy, batt_info);
	if (rc)
		return rc;

	rc = regmap_update_bits(chip->regmap,
				chip->base + CHARGING_ENABLE_CMD,
				CHARGING_ENABLE_CMD_BIT,
				CHARGING_ENABLE_CMD_BIT);
	if (rc < 0)
		return dev_err_probe(chip->dev, rc,
				     "could not enable charging\n");

	return 0;
}

/* Init sequence aligned with upstream qcom_smbx.c (SMB5), keeping Type-C/VBUS
 * owned by the TCPM and regulator drivers.
 */
static const struct smb5_register smb5_init_seq[] = {
	{ .addr = TYPE_C_CFG,
	  .mask = BC1P2_START_ON_CC_BIT,
	  .val = 0 },
	{ .addr = USBIN_OPTIONS_1_CFG,
	  .mask = HVDCP_AUTH_ALG_EN_CFG_BIT | HVDCP_AUTONOMOUS_MODE_EN_CFG_BIT |
		  BC1P2_SRC_DETECT_BIT | HVDCP_EN_BIT,
	  .val = BC1P2_SRC_DETECT_BIT },
	{ .addr = USBIN_ICL_OPTIONS,
	  .mask = USBIN_MODE_CHG_BIT,
	  .val = USBIN_MODE_CHG_BIT },
	{ .addr = USBIN_LOAD_CFG,
	  .mask = ICL_OVERRIDE_AFTER_APSD_BIT,
	  .val = 0 },
	/* Disable watchdog */
	{ .addr = SNARL_BARK_BITE_WD_CFG, .mask = 0xff, .val = 0 },
	{ .addr = WD_CFG,
	  .mask = WATCHDOG_TRIGGER_AFP_EN_BIT | WDOG_TIMER_EN_ON_PLUGIN_BIT |
		  BARK_WDOG_INT_EN_BIT,
	  .val = 0 },
	/* Hardware AICL: disable ADC-based AICL, rerun every 12s, allow
	 * suspend-on-collapse so a collapsing adapter does not stay latched.
	 */
	{ .addr = USBIN_AICL_OPTIONS_CFG,
	  .mask = USBIN_AICL_PERIODIC_RERUN_EN_BIT | USBIN_AICL_ADC_EN_BIT |
		  USBIN_AICL_EN_BIT | SUSPEND_ON_COLLAPSE_USBIN_BIT,
	  .val = USBIN_AICL_PERIODIC_RERUN_EN_BIT | USBIN_AICL_EN_BIT |
		 SUSPEND_ON_COLLAPSE_USBIN_BIT },
	{ .addr = AICL_RERUN_TIME_CFG,
	  .mask = AICL_RERUN_TIME_MASK,
	  .val = 1 }, /* 12 seconds */
};

static int smb5_init_hw(struct smb5_chip *chip)
{
	int rc, i;
	for (i = 0; i < ARRAY_SIZE(smb5_init_seq); i++) {
		dev_dbg(chip->dev, "%d: Writing 0x%02x to 0x%02x\n", i,
			smb5_init_seq[i].val, smb5_init_seq[i].addr);
		rc = regmap_update_bits(chip->regmap,
					chip->base + smb5_init_seq[i].addr,
					smb5_init_seq[i].mask,
					smb5_init_seq[i].val);
		if (rc < 0)
			return dev_err_probe(chip->dev, rc,
					     "%s: init command %d failed\n",
					     __func__, i);
	}
	return 0;
}

static int smb5_init_irq(struct smb5_chip *chip, int *irq, const char *name,
			 irqreturn_t (*handler)(int irq, void *data))
{
	int irqnum;
	int rc;

	irqnum = platform_get_irq_byname(to_platform_device(chip->dev), name);
	if (irqnum < 0)
		return irqnum;

	rc = devm_request_threaded_irq(chip->dev, irqnum, NULL, handler,
				       IRQF_ONESHOT, name, chip);
	if (rc < 0)
		return dev_err_probe(chip->dev, rc, "Couldn't request irq %s\n",
				     name);

	if (irq)
		*irq = irqnum;

	return 0;
}

static void smb5_restore_charge_state(void *data)
{
	struct smb5_chip *chip = data;
	int rc;

	rc = regmap_update_bits(chip->regmap,
				chip->base + CHARGING_ENABLE_CMD,
				CHARGING_ENABLE_CMD_BIT,
				chip->initial_charge_enable);
	if (rc < 0) {
		dev_err(chip->dev, "could not restore charging state: %d\n", rc);
		return;
	}

	rc = regmap_update_bits(chip->regmap,
				chip->base + USBIN_CMD_IL,
				USBIN_SUSPEND_BIT,
				chip->initial_usb_suspend);
	if (rc < 0)
		dev_err(chip->dev, "could not restore USB input state: %d\n", rc);
}

static int smb5_probe(struct platform_device *pdev)
{
	struct power_supply_config supply_config = {};
	struct power_supply_desc *desc;
	struct smb5_chip *chip;
	unsigned int reg;
	int rc, irq;

	chip = devm_kzalloc(&pdev->dev, sizeof(*chip), GFP_KERNEL);
	if (!chip)
		return -ENOMEM;

	chip->dev = &pdev->dev;
	chip->name = pdev->name;

	chip->regmap = dev_get_regmap(pdev->dev.parent, NULL);
	if (!chip->regmap)
		return dev_err_probe(chip->dev, -ENODEV,
				     "failed to locate the regmap\n");

	rc = device_property_read_u32(chip->dev, "reg", &chip->base);
	if (rc < 0)
		return dev_err_probe(chip->dev, rc,
				     "Couldn't read base address\n");

	chip->usb_in_v_chan = devm_iio_channel_get(chip->dev, "usb_in_v_div_16");
	if (IS_ERR(chip->usb_in_v_chan))
		return dev_err_probe(chip->dev, PTR_ERR(chip->usb_in_v_chan),
				     "Couldn't get usb_in_v_div_16 IIO channel\n");

	chip->usb_in_i_chan = devm_iio_channel_get(chip->dev, "usb_in_i_uv");
	if (IS_ERR(chip->usb_in_i_chan)) {
		return dev_err_probe(chip->dev, PTR_ERR(chip->usb_in_i_chan),
				     "Couldn't get usb_in_i_uv IIO channel\n");
	}

	rc = regmap_read(chip->regmap, chip->base + USBIN_CMD_IL, &reg);
	if (rc < 0)
		return dev_err_probe(chip->dev, rc,
				     "could not read USB input state\n");
	chip->initial_usb_suspend = reg & USBIN_SUSPEND_BIT;

	rc = regmap_read(chip->regmap, chip->base + CHARGING_ENABLE_CMD, &reg);
	if (rc < 0)
		return dev_err_probe(chip->dev, rc,
				     "could not read charging state\n");
	chip->initial_charge_enable = reg & CHARGING_ENABLE_CMD_BIT;

	rc = devm_add_action_or_reset(chip->dev, smb5_restore_charge_state, chip);
	if (rc < 0)
		return rc;

	/* Do not use bootloader charge limits while configuring SMB5. */
	rc = regmap_update_bits(chip->regmap, chip->base + USBIN_CMD_IL,
				USBIN_SUSPEND_BIT, USBIN_SUSPEND_BIT);
	if (rc < 0)
		return dev_err_probe(chip->dev, rc,
				     "could not suspend USB input\n");

	rc = regmap_update_bits(chip->regmap,
				chip->base + CHARGING_ENABLE_CMD,
				CHARGING_ENABLE_CMD_BIT, 0);
	if (rc < 0)
		return dev_err_probe(chip->dev, rc,
				     "could not disable charging\n");

	rc = smb5_init_hw(chip);
	if (rc < 0)
		return rc;

	supply_config.drv_data = chip;
	supply_config.fwnode = pdev->dev.fwnode;

	desc = devm_kzalloc(chip->dev, sizeof(smb5_psy_desc), GFP_KERNEL);
	if (!desc)
		return -ENOMEM;
	memcpy(desc, &smb5_psy_desc, sizeof(smb5_psy_desc));
	desc->name =
		devm_kasprintf(chip->dev, GFP_KERNEL, "%s-charger",
			       (const char *)device_get_match_data(chip->dev));
	if (!desc->name)
		return -ENOMEM;

	supply_config.drv_data = chip;
	supply_config.fwnode = pdev->dev.fwnode;

	chip->chg_psy =
		devm_power_supply_register(chip->dev, desc, &supply_config);
	if (IS_ERR(chip->chg_psy))
		return dev_err_probe(chip->dev, PTR_ERR(chip->chg_psy),
				     "failed to register power supply\n");

	rc = devm_delayed_work_autocancel(chip->dev, &chip->status_change_work,
					  smb5_status_change_work);
	if (rc)
		return dev_err_probe(chip->dev, rc,
				     "Failed to init status change work\n");

	rc = smb5_init_irq(chip, &irq, "bat-ov", smb5_handle_batt_overvoltage);
	if (rc < 0)
		return rc;

	rc = smb5_init_irq(chip, &chip->cable_irq, "usbin-plugin",
			   smb5_handle_usb_plugin);
	if (rc < 0)
		return rc;

	rc = smb5_init_irq(chip, &irq, "usbin-icl-change",
			   smb5_handle_usb_icl_change);
	if (rc < 0)
		return rc;
	rc = smb5_init_irq(chip, &irq, "wdog-bark", smb5_handle_wdog_bark);
	if (rc < 0)
		return rc;

	rc = dev_pm_set_wake_irq(chip->dev, chip->cable_irq);
	if (rc < 0)
		return dev_err_probe(chip->dev, rc, "Couldn't set wake irq\n");

	chip->psy_nb.notifier_call = smb5_psy_changed;
	rc = power_supply_reg_notifier(&chip->psy_nb);
	if (rc < 0)
		return dev_err_probe(chip->dev, rc,
				     "Couldn't register power supply notifier\n");

	rc = devm_add_action_or_reset(chip->dev, smb5_unreg_psy_notifier, chip);
	if (rc < 0)
		return rc;

	devm_remove_action(chip->dev, smb5_restore_charge_state, chip);

	platform_set_drvdata(pdev, chip);

	/* Initialise charger state */
	schedule_delayed_work(&chip->status_change_work, 0);

	return 0;
}

static const struct of_device_id smb5_match_id_table[] = {
	{ .compatible = "qcom,pm8150b-charger", .data = "pm8150b" },
	{ /* sentinal */ }
};
MODULE_DEVICE_TABLE(of, smb5_match_id_table);

static struct platform_driver qcom_spmi_smb5 = {
	.probe = smb5_probe,
	.driver = {
		.name = "qcom-pm8150b-charger",
		.of_match_table = smb5_match_id_table,
		},
};

module_platform_driver(qcom_spmi_smb5);

MODULE_AUTHOR("Caleb Connolly <caleb.connolly@linaro.org>");
MODULE_DESCRIPTION("Qualcomm SMB5 Charger Driver");
MODULE_LICENSE("GPL");
