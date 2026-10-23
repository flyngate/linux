// SPDX-License-Identifier: GPL-2.0+
/*
 * Apple/Samsung S5L8720 USB OTG PHY.
 *
 * Used by the S5L8740 (iPod nano 7G) device tree as well ("apple,s5l8720-otgphy").
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/phy/phy.h>
#include <linux/delay.h>
#include <linux/io.h>

struct s5l8720_usbphy {
	struct device *dev;
	struct phy *phy;
	void __iomem *base;
	void __iomem *otg;	/* DWC2 controller registers */
	void __iomem *clk;	/* clock-gate registers */
};

#define S5L8720_OTGPHY_PWR	0x00
#define S5L8720_OTGPHY_CON	0x04
#define S5L8720_OTGPHY_RSTCON	0x08
#define S5L8720_OTGPHY_VLDCON	0x1C
#define S5L8720_OTGPHY_RESCON	0x34
#define S5L8720_OTGPHY_TUNE1	0x40
#define S5L8720_OTGPHY_TUNE2	0x44
#define S5L8720_OTGPHY_RSV	0x100

#define S5L87XX_OTG_BASE	0x38400000
#define S5L87XX_CLK_BASE	0x3c500000
#define S5L87XX_OTG_PCGCCTL	0xe00
#define S5L87XX_OTG_DCTL	0x804
#define S5L87XX_PWRCON0		0x48
#define S5L87XX_PWRCON1		0x4c
/* USB clock gates: PWRCON0 bit 2 (usb-otg), PWRCON1 bit 3 (usb2-phy) */
#define S5L87XX_GATE_USB_OTG_BIT	2
#define S5L87XX_GATE_USB2_PHY_BIT	3

static inline void phy_bits_set(void __iomem *addr, u32 bits)
{
	writel(readl(addr) | bits, addr);
}

static inline void phy_bits_clr(void __iomem *addr, u32 bits)
{
	writel(readl(addr) & ~bits, addr);
}

static inline void phy_bits_clrset(void __iomem *addr, u32 clear, u32 set)
{
	writel((readl(addr) & ~clear) | set, addr);
}

static int s5l8720_usbphy_phy_init(struct phy *phy)
{
	return 0;
}

static int s5l8720_usbphy_phy_exit(struct phy *phy)
{
	return 0;
}

/*
 * Port of U-Boot's arch/arm/mach-s5l87xx/s5l8740-otg-phy.c ("Fix USB PHY when
 * loading after bootloader").
 *
 * Loading Linux from a bootloader (U-Boot) leaves two things behind that the
 * plain power-on sequence does not repair:
 *
 *  - PCGCCTL has GateHclk/StopPclk set by the previous stage. The DWC2 core
 *    then still drives the D+ pull-up (the host sees a high-speed device) but
 *    never answers a control transfer, so enumeration dies with
 *    "device descriptor read/64, error -71".
 *  - The 7G PHY wants its 24 MHz reference selected, the *valid* signal
 *    overrides in VLDCON and the PLL/driver tuning written while it is held
 *    in reset.
 */
static int s5l8720_usbphy_phy_power_on(struct phy *phy)
{
	struct s5l8720_usbphy *usbphy = phy_get_drvdata(phy);
	void __iomem *b = usbphy->base;

	/* clock gates: a cleared bit means the gate is ON */
	writel(readl(usbphy->clk + S5L87XX_PWRCON0) & ~BIT(S5L87XX_GATE_USB_OTG_BIT),
	       usbphy->clk + S5L87XX_PWRCON0);
	writel(readl(usbphy->clk + S5L87XX_PWRCON1) & ~BIT(S5L87XX_GATE_USB2_PHY_BIT),
	       usbphy->clk + S5L87XX_PWRCON1);

	/* disable USB suspend: clear PCGCCTL GateHclk and StopPclk */
	phy_bits_clr(usbphy->otg + S5L87XX_OTG_PCGCCTL, BIT(1) | BIT(0));
	udelay(100);

	writel(0x0, b + S5L8720_OTGPHY_PWR);	/* power up */
	udelay(10);
	writel(0x1, b + S5L8720_OTGPHY_CON);	/* 24 MHz reference clock */
	phy_bits_set(b + S5L8720_OTGPHY_RESCON, BIT(2));
	writel(BIT(2), b + S5L8720_OTGPHY_VLDCON);

	/* tuning is written with the PLL and the PHY held in reset */
	writel(BIT(3) | BIT(0), b + S5L8720_OTGPHY_RSTCON);
	udelay(20);
	phy_bits_clrset(b + S5L8720_OTGPHY_TUNE1, 0x7ff, 0x347);
	phy_bits_clrset(b + S5L8720_OTGPHY_TUNE2, 0xfff, 0xe7f);
	phy_bits_set(b + S5L8720_OTGPHY_RSV, BIT(0));
	udelay(10);
	writel(0x0, b + S5L8720_OTGPHY_RSTCON);
	mdelay(1);

	writel(BIT(2) | BIT(1), b + S5L8720_OTGPHY_VLDCON);
	mdelay(10);

	dev_dbg(usbphy->dev, "OTG PHY on (PCGCCTL=0x%08x DCTL=0x%08x)\n",
		readl(usbphy->otg + S5L87XX_OTG_PCGCCTL),
		readl(usbphy->otg + S5L87XX_OTG_DCTL));
	return 0;
}

static int s5l8720_usbphy_phy_power_off(struct phy *phy)
{
	struct s5l8720_usbphy *usbphy = phy_get_drvdata(phy);
	void __iomem *b = usbphy->base;

	phy_bits_set(usbphy->otg + S5L87XX_OTG_PCGCCTL, BIT(1) | BIT(0));
	writel(0xff, b + S5L8720_OTGPHY_PWR);
	mdelay(10);
	writel(0xff, b + S5L8720_OTGPHY_RSTCON);
	mdelay(10);
	writel(4, b + S5L8720_OTGPHY_VLDCON);
	return 0;
}


static const struct phy_ops s5l8720_usbphy_phy_ops = {
	.init = s5l8720_usbphy_phy_init,
	.exit = s5l8720_usbphy_phy_exit,
	.power_on = s5l8720_usbphy_phy_power_on,
	.power_off = s5l8720_usbphy_phy_power_off,
	.owner = THIS_MODULE,
};

static int s5l8720_usbphy_probe(struct platform_device *pdev)
{
	struct s5l8720_usbphy *usbphy;
	struct phy_provider *phy_provider;
	struct device *dev = &pdev->dev;
	int ret;

	usbphy = devm_kzalloc(dev, sizeof(*usbphy), GFP_KERNEL);
	if (!usbphy)
		return -ENOMEM;
	usbphy->dev = dev;
	dev_set_drvdata(dev, usbphy);

	usbphy->base = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(usbphy->base))
		return PTR_ERR(usbphy->base);

	usbphy->otg = devm_ioremap(dev, S5L87XX_OTG_BASE, 0x1000);
	usbphy->clk = devm_ioremap(dev, S5L87XX_CLK_BASE, 0x100);
	if (!usbphy->otg || !usbphy->clk)
		return -ENOMEM;

	usbphy->phy = devm_phy_create(dev, NULL, &s5l8720_usbphy_phy_ops);
	if (IS_ERR(usbphy->phy)) {
		ret = PTR_ERR(usbphy->phy);
		dev_err(dev, "failed to create phy: %d\n", ret);
		return ret;
	}

	phy_set_drvdata(usbphy->phy, usbphy);
	phy_provider = devm_of_phy_provider_register(&pdev->dev,
							 of_phy_simple_xlate);

	return PTR_ERR_OR_ZERO(phy_provider);
}

static void s5l8720_usbphy_remove(struct platform_device *pdev)
{
}

static const struct of_device_id s5l8720_usbphy_of_match[] = {
	{ .compatible = "apple,s5l8720-otgphy", },
	{ },
};
MODULE_DEVICE_TABLE(of, s5l8720_usbphy_of_match);

static struct platform_driver s5l8720_usbphy_driver = {
	.probe = s5l8720_usbphy_probe,
	.remove = s5l8720_usbphy_remove,
	.driver = {
		.of_match_table = s5l8720_usbphy_of_match,
		.name = "s5l8720-usbphy",
	}
};
module_platform_driver(s5l8720_usbphy_driver);
