struct arpreq {
	struct sockaddr arp_pa;
	struct sockaddr arp_ha;
	int arp_flags;
	unsigned short at_length;
	union if_dependent ifd;
	unsigned int ifType;
};
