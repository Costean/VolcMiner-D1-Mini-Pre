#!/bin/sh
# Costean OS: ring-buffer samples as JSON. range=1h|6h|24h (default 24h).
printf "Status: 200\nContent-Type: application/json\n\n"
range=24h
# QUERY_STRING is range=1h
qs=$QUERY_STRING
case $qs in
	*range=1h*) range=1h ;;
	*range=6h*) range=6h ;;
	*range=24h*) range=24h ;;
esac
n=1440
case $range in
	1h) n=60 ;;
	6h) n=360 ;;
	24h) n=1440 ;;
esac
RING=/tmp/costean-sample.ring
[ -f "$RING" ] || [ ! -f /config/costean-sample.hist ] || RING=/config/costean-sample.hist
if [ ! -f "$RING" ]; then
	printf '{"range":"%s","points":[]}\n' "$range"
	exit 0
fi
# Last n lines. No head -c. awk builds JSON.
RANGE="$range" N="$n" RING="$RING" awk '
function isnum(s){ return (s ~ /^[+-]?[0-9]+([.][0-9]*)?$/) }
function num_or_null(s){ if(isnum(s)) return s; return "null" }
BEGIN {
	n=ENVIRON["N"]+0
	if(n<1) n=1440
	# Read all, keep a sliding window (busybox awk is fine for 1440 lines).
	c=0
	while((getline line < ENVIRON["RING"])>0){
		if(line ~ /^[ \t]*#/) continue
		if(line ~ /^[ \t]*$/) continue
		c++
		buf[c]=line
	}
	close(ENVIRON["RING"])
	start=c-n+1
	if(start<1) start=1
	printf "{\"range\":\"%s\",\"points\":[", ENVIRON["RANGE"]
	sep=""
	for(i=start;i<=c;i++){
		nf=split(buf[i], a, /[ \t]+/)
		if(nf<3) continue
		ts=a[1]; m5=a[2]; mav=a[3]
		t0=(nf>=4)?a[4]:"-"; t1=(nf>=5)?a[5]:"-"
		f0=(nf>=6)?a[6]:0; f1=(nf>=7)?a[7]:0
		d0=(nf>=8)?a[8]:0; d1=(nf>=9)?a[9]:0; d2=(nf>=10)?a[10]:0
		printf "%s{\"ts\":%s,\"mhs_5s\":%s,\"mhs_av\":%s,\"temp1\":%s,\"temp2\":%s,\"fan1\":%s,\"fan2\":%s,\"dacc0\":%s,\"dacc1\":%s,\"dacc2\":%s}", \
			sep, num_or_null(ts), num_or_null(m5), num_or_null(mav), \
			num_or_null(t0), num_or_null(t1), num_or_null(f0), num_or_null(f1), \
			num_or_null(d0), num_or_null(d1), num_or_null(d2)
		sep=","
	}
	printf "]}\n"
}
'
