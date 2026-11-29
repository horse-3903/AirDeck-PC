#include "bluetoothlink.hpp"

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <winrt/Windows.Devices.Bluetooth.Rfcomm.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Networking.Sockets.h>
#include <winrt/Windows.Storage.Streams.h>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <QDebug>

namespace
{
using namespace winrt;
using namespace Windows::Devices::Bluetooth::Rfcomm;
using namespace Windows::Networking::Sockets;
using namespace Windows::Storage::Streams;

// The service the AirDeck app looks for. It matches BluetoothLink in the Android app.
const winrt::guid kServiceId{0x6a1b2c3d, 0x4e5f, 0x4a6b, {0x8c, 0x7d, 0x41, 0x69, 0x72, 0x44, 0x63, 0x6b}};

std::mutex gLock;
RfcommServiceProvider gProvider{nullptr};
StreamSocketListener gListener{nullptr};
std::atomic<int> gPort{0};

void relay(StreamSocket socket)
{
	try
	{
		winrt::init_apartment();
	}
	catch (...)
	{
	}
	SOCKET tcp = INVALID_SOCKET;
	try
	{
		const std::string remote = winrt::to_string(socket.Information().RemoteAddress().DisplayName());
		tcp = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		sockaddr_in address{};
		address.sin_family = AF_INET;
		address.sin_port = htons(static_cast<u_short>(gPort.load()));
		inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
		if (tcp == INVALID_SOCKET || ::connect(tcp, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0)
		{
			socket.Close();
			return;
		}
		int one = 1;
		setsockopt(tcp, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&one), sizeof(one));
		// The server reads this first line to tell Bluetooth devices apart, since they all arrive from this PC
		const std::string via = "VGPVIA:bt:" + remote + "\n";
		::send(tcp, via.data(), static_cast<int>(via.size()), 0);

		std::thread toPhone([&socket, tcp]() {
			try
			{
				winrt::init_apartment();
			}
			catch (...)
			{
			}
			try
			{
				DataWriter writer{socket.OutputStream()};
				char buffer[4096];
				for (;;)
				{
					const int n = ::recv(tcp, buffer, sizeof(buffer), 0);
					if (n <= 0)
						break;
					writer.WriteBytes(array_view<const uint8_t>(reinterpret_cast<const uint8_t *>(buffer), reinterpret_cast<const uint8_t *>(buffer) + n));
					writer.StoreAsync().get();
				}
			}
			catch (...)
			{
			}
		});

		try
		{
			DataReader reader{socket.InputStream()};
			reader.InputStreamOptions(InputStreamOptions::Partial);
			for (;;)
			{
				const uint32_t n = reader.LoadAsync(4096).get();
				if (n == 0)
					break;
				std::vector<uint8_t> bytes(n);
				reader.ReadBytes(bytes);
				if (::send(tcp, reinterpret_cast<const char *>(bytes.data()), static_cast<int>(n), 0) <= 0)
					break;
			}
		}
		catch (...)
		{
		}
		::shutdown(tcp, SD_BOTH);
		toPhone.join();
		::closesocket(tcp);
		tcp = INVALID_SOCKET;
		socket.Close();
	}
	catch (...)
	{
		if (tcp != INVALID_SOCKET)
			::closesocket(tcp);
	}
}
} // namespace

void BluetoothLink::start(int tcpPort)
{
	gPort = tcpPort;
	std::thread([]() {
		try
		{
			winrt::init_apartment();
			std::lock_guard<std::mutex> lock(gLock);
			if (gProvider)
				return;
			WSADATA data;
			WSAStartup(MAKEWORD(2, 2), &data);
			gProvider = RfcommServiceProvider::CreateAsync(RfcommServiceId::FromUuid(kServiceId)).get();
			gListener = StreamSocketListener();
			gListener.ConnectionReceived([](StreamSocketListener const &, StreamSocketListenerConnectionReceivedEventArgs const &args) {
				StreamSocket socket = args.Socket();
				std::thread([socket]() { relay(socket); }).detach();
			});
			gListener.BindServiceNameAsync(gProvider.ServiceId().AsString(), SocketProtectionLevel::BluetoothEncryptionAllowNullAuthentication).get();
			gProvider.StartAdvertising(gListener, true);
			qInfo() << "Bluetooth service is advertised";
		}
		catch (const winrt::hresult_error &e)
		{
			qWarning() << "Bluetooth could not start:" << QString::fromStdWString(std::wstring(e.message()));
			gProvider = nullptr;
			gListener = nullptr;
		}
		catch (...)
		{
			qWarning() << "Bluetooth could not start";
		}
	}).detach();
}

void BluetoothLink::stop()
{
	std::lock_guard<std::mutex> lock(gLock);
	try
	{
		if (gProvider)
			gProvider.StopAdvertising();
		if (gListener)
			gListener.Close();
	}
	catch (...)
	{
	}
	gProvider = nullptr;
	gListener = nullptr;
}

#else

void BluetoothLink::start(int) {}
void BluetoothLink::stop() {}

#endif
