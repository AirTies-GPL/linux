/*
 * NVRAM variable manipulation (Linux kernel half)
 *
 * Copyright (C) 2013, Broadcom Corporation. All Rights Reserved.
 * 
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 * 
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY
 * SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION
 * OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN
 * CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 *
 * $Id: nvram_linux.c,v 1.10 2010-09-17 04:51:19 $
 */

#include <linux/version.h>

#if LINUX_VERSION_CODE < KERNEL_VERSION(2,6,36)
#include <linux/config.h>
#endif

#include <linux/init.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/interrupt.h>
#include <linux/spinlock.h>
#include <linux/slab.h>
#include <linux/bootmem.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/mtd/mtd.h>

#include <typedefs.h>
#include <bcmendian.h>
#include <bcmnvram.h>
#include <bcmutils.h>
#include <bcmdefs.h>
#include <hndsoc.h>
#include <siutils.h>
#include <hndmips.h>
#include <hndsflash.h>
#ifdef CONFIG_MTD_NFLASH
#include <nflash.h>
#endif


/*AIRTIES READ ONLY BOOT CONFIG DATA IN RAM*/
#ifdef CONFIG_AIR_BAL
/* below offsets are defined in linker script,
   and air-bal bootloader copies initial
   environment data in the memory area
   pointed by _boot_config. 
 */
extern  unsigned long _boot_config;
extern  unsigned long _boot_config_end;
static unsigned long __size_of_config;
#endif

int nvram_space = DEF_NVRAM_SPACE;

/* Temp buffer to hold the nvram transfered romboot CFE */
char __initdata ram_nvram_buf[MAX_NVRAM_SPACE] __attribute__((aligned(PAGE_SIZE)));

/* /\* In BSS to minimize text size and page aligned so it can be mmap()-ed *\/ */
/* static char nvram_buf[MAX_NVRAM_SPACE] __attribute__((aligned(PAGE_SIZE)));  */
/* static bool nvram_inram = FALSE; */

static char *early_nvram_get(const char *name);
#ifdef MODULE
#define early_nvram_get(name) nvram_get(name)
#else /* !MODULE */

/* Probe for NVRAM header */
static int
early_nvram_init(void)
{
	__size_of_config = (_boot_config_end - _boot_config);
	nvram_space = __size_of_config;
	return 0;
}

/* Early (before mm or mtd) read-only access to NVRAM */
static char *
early_nvram_get(const char *name)
{
	unsigned char * nam =  NULL;
	unsigned char * nxt = NULL;
	unsigned char * env = NULL;
	char * value = NULL;
	
	if (!name)
		return NULL;

	for(env = &_boot_config; *env; env = nxt +1){
		for(nxt = env; *nxt; nxt++);
		for(nam =env; *nam && *nam != '='; nam++);
		if('=' == *nam  &&
		   strlen(name) == (nam - env) &&
		   0 == memcmp(name, env, (nam -env) ) ) {
			value = ((const char *)nam+1);
		}
	}
	return value;
}

static int
early_nvram_getall(char *buf, int count)
{
	char *var, *end;
	int len = 0;
	var  = (char*)(&_boot_config);
	
	bzero(buf, count);
	if(count > __size_of_config)
		count = __size_of_config;

	printk(KERN_ERR "early_nvram_getall <-> supressed by airties\n");
	/* Write name=value\0 ... \0\0 */
	for (; *var; var += strlen(var) + 1) {
		if ((count - len) <= (strlen(var) + 1))
			break;
		len += sprintf(buf + len, "%s", var) + 1;
	}

	return 0;
}
#endif /* !MODULE */

extern char * _nvram_get(const char *name);
extern int _nvram_set(const char *name, const char *value);
extern int _nvram_unset(const char *name);
extern int _nvram_getall(char *buf, int count);
extern int _nvram_commit(struct nvram_header *header);
extern int _nvram_init(si_t *sih);
extern void _nvram_exit(void);

/* Globals */
static spinlock_t nvram_lock = SPIN_LOCK_UNLOCKED;
static struct semaphore nvram_sem;
static unsigned long nvram_offset = 0;
static int nvram_major = -1;
static struct class *nvram_class = NULL;
static struct mtd_info *nvram_mtd = NULL;

int
_nvram_read(char *buf)
{
	printk(KERN_ERR "_nvram_read  <-> supressed by airties\n");
	memcpy(buf,_boot_config,__size_of_config);
	return 0;
}

struct nvram_tuple *
_nvram_realloc(struct nvram_tuple *t, const char *name, const char *value)
{
	if ((nvram_offset + strlen(value) + 1) > __size_of_config)
		return NULL;

	if (!t) {
		if (!(t = kmalloc(sizeof(struct nvram_tuple) + strlen(name) + 1, GFP_ATOMIC)))
			return NULL;

		/* Copy name */
		t->name = (char *) &t[1];
		strcpy(t->name, name);

		t->value = NULL;
	}

	/* Copy value */
	if (t->value == NULL || strlen(t->value) < strlen(value)) {
		/* Alloc value space */
		t->value = ((char*)(&_boot_config))[nvram_offset];
		strcpy(t->value, value);
		nvram_offset += strlen(value) + 1;
	} else if( 0 != strcmp(t->value, value)) {
		/* In place */
		strcpy(t->value, value);
	} 

	return t;
}

void
_nvram_free(struct nvram_tuple *t)
{
	if (!t) {
		nvram_offset = 0;
		/*memset( nvram_buf, 0, sizeof(nvram_buf) );*/
	} else {
		kfree(t);
	}
}

int
nvram_init(void *sih)
{
	__size_of_config = (_boot_config_end - _boot_config);
	nvram_space = __size_of_config;
	return 0;
}

int
nvram_set(const char *name, const char *value)
{
	printk(KERN_ERR "nvram_set  <-> supressed by airties\n");
	return 0;
}


char *
nvram_get(const char *name)
{
	return early_nvram_get(name);
}

int
nvram_unset(const char *name)
{
	printk(KERN_ERR "_nvram_unset  <-> supressed by airties\n");
	return 0;
}

int
nvram_commit(void)
{
	/* char *buf; */
	printk(KERN_ERR "nvram_commit  <-> supressed by airties\n");
	return 0;
}

int
nvram_getall(char *buf, int count)
{
	unsigned long flags;
	int ret;
	spin_lock_irqsave(&nvram_lock, flags);
	ret = early_nvram_getall(buf, count);
	spin_unlock_irqrestore(&nvram_lock, flags);
	return ret;
}

EXPORT_SYMBOL(nvram_init);
EXPORT_SYMBOL(nvram_get);
EXPORT_SYMBOL(nvram_getall);
EXPORT_SYMBOL(nvram_set);
EXPORT_SYMBOL(nvram_unset);
EXPORT_SYMBOL(nvram_commit);
