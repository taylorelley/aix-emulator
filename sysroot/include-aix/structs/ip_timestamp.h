struct ip_timestamp {
	union {
		unsigned long ipt_w;
		struct {
			unsigned int
				ipt_xcode:8,
				ipt_xlen:8,
				ipt_xptr:8,
				ipt_xoflw:4,
				ipt_xflg:4;
		} ip_x;
	} ipt_clpof;
	union ipt_timestamp {
		unsigned int ipt_time[1];
		struct ipt_ta {
			struct in_addr ipt_addr;
			unsigned int ipt_time;
		} ipt_ta[1];
	} ipt_timestamp;
};