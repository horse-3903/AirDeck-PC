#pragma once

// Lets a phone that is paired with this PC connect over Bluetooth. Every Bluetooth connection is relayed to the
// server's own TCP port on this PC, so the protocol, the join code and the controllers all work as they do over a
// network. Only Windows has it.
class BluetoothLink
{
public:
	// Starts advertising the service. Returns quickly: the setup happens on its own thread.
	static void start(int tcpPort);
	static void stop();
};
