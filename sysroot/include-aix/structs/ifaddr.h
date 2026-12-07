struct ifaddr {
	struct sockaddr * ifa_addr;
	struct sockaddr * ifa_dstaddr;
	struct sockaddr * ifa_netmask;
	struct ifnet * ifa_ifp;
	struct ifaddr * ifa_next;
	void (*ifa_rtrequest)();
	struct rtentry * ifa_rt;
	unsigned short ifa_flags;
	short ifa_refcnt;
	short ifa_origin;
	struct timeval ifa_created;
	struct timeval ifa_lastupdate;
};
