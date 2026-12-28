include $(DEVKITPPC)/wii_rules

wltest.dol: source/main.c
	$(CC) -O2 -Wall $(MACHDEP) -I$(LIBOGC_INC) $< -L$(LIBOGC_LIB) -lfat -lwiiuse -lbte -logc -lm -o wltest.elf
	$(DEVKITPRO)/tools/bin/elf2dol wltest.elf $@
