/**
 * @file	power-led.c
 * @author	burak ovali <burak.ovali@airties.com>
 * @date        13.11.2014
 * @version	0.1 creation
 * @copyright   GPL II, Copyright (C) AirTies Corporation, 2014
 * @brief	Early launched kernel module aimed to control power led blinking
 * behaviour.
 * 
 *
 */
#include <linux/init.h>
#include <linux/module.h>
#include <asm/io.h>
#include <linux/kernel.h>
#include <linux/timer.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/platform_device.h>
#include <linux/power-led.h>
#include <bcmutils.h>
#include <siutils.h>

/*forward declarations*/
static si_t *bcm4708_sih_get(void);
static void bcm4708_gpio_set(int gpio, int val);
static unsigned long bcm4708_gpio_read(void);
static void bcm4708_gpio_config(int gpio, int is_output);
static void timer_handler(unsigned long arg);
static ssize_t set_callback_period(struct device* dev,
				   struct device_attribute* attr,
				   const char* buf, size_t count);
static ssize_t show_callback_period(struct device *dev,
				    struct device_attribute *attr,
				    char *buf);
static int led_probe(struct platform_device * dev);
static int led_remove(struct platform_device * dev);
static int __init power_led_init(void);
static void __exit power_led_exit(void);
/*private declarations*/
static struct timer_list  blink_timer;
static int blink_period = 1000;
static int led_gpio_pin;
static DEVICE_ATTR(period,
		   S_IWUSR | S_IWGRP | S_IWOTH,\
		   show_callback_period	\
                  , set_callback_period);

static struct attribute *led_attr[] = {
    &dev_attr_period.attr,
    NULL,
};

static struct platform_driver power_led_driver = {
	.driver = {
		.name ="power-led",
		.owner = THIS_MODULE,
	},
	.probe = led_probe,
	.remove = led_remove,
};

static struct attribute_group pw_led_attr = {
	.attrs = led_attr,
};



#define OUTPUT 1
#define INPUT 0

/**
 * Returns GPIO handler.
 *
 * @param N/A
 * @return si_t Handle for gpio core
 */
static si_t *bcm4708_sih_get(void)
{
        static si_t *gpio_sih = NULL;

        if (!gpio_sih)
                gpio_sih = si_kattach(SI_OSH);
        return gpio_sih;
}


/**
 * Sets output value of specific gpio
 *
 * @param[in] gpio Gpio id to control
 * @param[in] val - High or low logic
 * @return N/A
 */
static void bcm4708_gpio_set(int gpio, int val)
{
        si_t *sih = bcm4708_sih_get();
        if (sih)
                si_gpioout(sih, (1 << gpio),
			   val ? (1 << gpio) : 0, GPIO_HI_PRIORITY);
        else
                printk(KERN_ERR
		       "air_led ERROR func:%s si handler could not be taken\n",
		       __func__);
}

/**
 * Reads value of an input gpio pin
 *
 * @param N/A
 * @return -1 Error
 * @return 0,1 represents low and high logic
 */
static unsigned long bcm4708_gpio_read(void)
{
        si_t *sih = bcm4708_sih_get();

        if (sih)
                return si_gpioin(sih);

	printk(KERN_ERR
	       "air_led ERROR func:%s si handler could not be taken\n",
	       __func__);
        return -1;
}

/**
 *
 * Sets specified gpio pin as input / output
 *
 * @param[in] gpio
 * @param[in] is_output
 * @return N/A
 */
static void bcm4708_gpio_config(int gpio, int is_output)
{
        si_t *sih = bcm4708_sih_get();

        if (sih)
                si_gpioouten(sih,
			     (1 << gpio),
			     is_output ? (1 << gpio) :
			     0,GPIO_HI_PRIORITY);
        else
                printk(KERN_ERR
		       "air_led ERROR func:%s si handler could not be taken\n",
		       __func__);
}

/**
 * Timer callback toggles power led state
 *
 * @param[in] arg Not used
 * @return N/A
 */
static void timer_handler(unsigned long arg)
{
	static  bool on = true;
	on = !on;
	bcm4708_gpio_set(led_gpio_pin, on);
	mod_timer(&blink_timer,
		  jiffies +
		  msecs_to_jiffies(blink_period));
}

/**
 * Blink period can be set over sys/devices/platform/period
 *
 * @param[in] dev Handle for device
 * @param[in] attr Handle for device attributes
 * @param[in] buf Period in ms specified as a string
 * @param[in] count Size of buffer
 * @return EINVAL For invalid period range
 * @return count SUCCESS
 */
static ssize_t set_callback_period(struct device* dev,
				   struct device_attribute* attr,
				   const char* buf, size_t count)
{
	long period_value = -1;
	char ** tmp = NULL;

	if ((period_value = simple_strtoul(buf, tmp, 10)) < 0)
		return -EINVAL;

	/*setting 0 for the blink timer has a special meaning of termination*/
	if(0 == period_value){
		del_timer(&blink_timer);
	}
	
	if (period_value < 100 )
		return -EINVAL;

	blink_period = period_value;
	return count;
}

/**
 * Returns blink period in ms , called
 * over sys filesystem.
 *
 * @param[in] dev Handle for device
 * @param[in] attr Handle for attribute object
 * @param[out] buf Buffer to copy period as string
 * @return Number of bytes copied to the buffer
 */
static ssize_t show_callback_period(struct device *dev,
				    struct device_attribute *attr,
				    char *buf)
{
        return sprintf(buf, "Period = %x\n", blink_period);
}
 
/**
 * This function is called by platform subsytem after matched with
 * a power led device
 *
 * @param[in] dev Handle for platform device
 * @ereturn 0 - SUCCESS
 */
static int led_probe(struct platform_device * dev)
{
	int result;
	struct power_led * p_data  =  (struct power_led*)dev->dev.platform_data;

	led_gpio_pin = p_data->gpio_num;
	printk(KERN_INFO
	       "Power led at gpio:%d\n",
	       led_gpio_pin);
	bcm4708_gpio_config(led_gpio_pin, OUTPUT);

	blink_period = p_data->blink_period_ms;
	setup_timer(&blink_timer, timer_handler, 0);
	result = mod_timer(&blink_timer, jiffies + msecs_to_jiffies(blink_period));

	BUG_ON(result < 0);
	sysfs_create_group(&dev->dev.kobj, &pw_led_attr);

	return 0;
}

/**
 * Called during driver removal, releases
 * allocated system reosurces
 *
 * @param[in] dev Handle for platform_device
 * @return 0 - SUCCESS
 */
static int led_remove(struct platform_device * dev)
{
	int result;

	del_timer(&blink_timer);
	sysfs_remove_group(&dev->dev.kobj,
			   &pw_led_attr);

	return 0;
}


/**
 * Registers power led driver with the kernel
 *
 * @param N/A
 * @return 0 Success
 */
static int __init power_led_init(void)
{
	printk(KERN_INFO"Registering power led driver...\n");
	platform_driver_register(&power_led_driver);
	return 0;
}


/**
 * Releases allocated timer and unregister
 * power led module with the kernel
 *
 * @param[in] N/A
 * @return N/A
 */
static void __exit power_led_exit(void)
{
    printk(KERN_INFO "Unregistering power led driver...\n");
    platform_driver_unregister(&power_led_driver);
    del_timer(&blink_timer);
}

/**
 * Global interface for disabling this platform device
 *
 * Releases allocated timer and unregister
 * power led module with the kernel
 *
 * @param[in] N/A
 * @return N/A
 */
void early_led_blink_disable(void)
{
    printk(KERN_INFO "%s: Deleting power led timer...\n", __func__);
    del_timer(&blink_timer);
}
EXPORT_SYMBOL(early_led_blink_disable);


core_initcall(power_led_init );
module_exit(power_led_exit);
MODULE_LICENSE("GPL");
MODULE_AUTHOR("Burak Ovali <burak.ovali@airties.com>");
MODULE_DESCRIPTION("Early led blink driver");
