# Costean OS: extra cgminer argv for pool split.
# When /config/costean-split.conf has ENABLED=1, emit --load-balance.
# When the file is missing or Enabled is Off (the default), emit nothing
# so the start command stays stock failover.
costean_cgminer_extra() {
	COSTEA_CGMINER_EXTRA=""
	if [ -f /config/costean-split.conf ]; then
		_costean_en=$(sed -n 's/^ENABLED=//p' /config/costean-split.conf)
		_costean_en=$(printf '%s' "$_costean_en" | tr -d ' \r\n')
		if [ "x$_costean_en" = "x1" ]; then
			COSTEA_CGMINER_EXTRA="--load-balance"
		fi
		unset _costean_en
	fi
}
