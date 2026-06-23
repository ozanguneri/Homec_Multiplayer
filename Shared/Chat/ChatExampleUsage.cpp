#include "Chat/ChatProtocol.h"
#include "Homec/GameServer/Chat/ChatService.h"
#include "Homec/GameServer/Chat/TcpPacketReader.h"
#include "GameClient/ChatClientProtocol.h"

#include <iostream>
#include <vector>

namespace
{
	using Homec::Chat::ChatChannel;
	using Homec::Chat::ChatMessage;
	using Homec::GameServer::Chat::ChatService;
	using Homec::GameServer::Chat::ClientSession;
	using Homec::GameServer::Chat::TcpPacketReader;

	void ExampleClientSideBuild()
	{
		const std::vector<uint8_t> packet = Homec::GameClient::BuildChatPacket(
			ChatChannel::Local,
			0,
			"selam");

		std::cout << "Client built Local chat packet with " << packet.size() << " bytes." << std::endl;
	}

	void ExampleServerSideReadAndBroadcast()
	{
		ChatService chatService;

		ClientSession sender;
		sender.PlayerId = 1001;
		sender.ConnectionId = 5001;
		sender.MapId = 1;
		sender.ChannelId = 1;
		sender.X = 10.0f;
		sender.Y = 0.0f;
		sender.Z = 10.0f;
		sender.Username = "Sender";
		sender.SendBinaryPacket = [](const std::vector<uint8_t>& packet)
		{
			ChatMessage incoming;
			std::string error;
			if (Homec::Chat::TryDeserializeChatMessage(packet, true, incoming, &error))
			{
				std::cout << "Sender received [" << Homec::Chat::ToString(incoming.Channel)
						  << "] from=" << incoming.SenderId
						  << " message='" << incoming.Message << "'" << std::endl;
			}
		};

		ClientSession nearbyPlayer;
		nearbyPlayer.PlayerId = 1002;
		nearbyPlayer.ConnectionId = 5002;
		nearbyPlayer.MapId = 1;
		nearbyPlayer.ChannelId = 1;
		nearbyPlayer.X = 20.0f;
		nearbyPlayer.Y = 0.0f;
		nearbyPlayer.Z = 15.0f;
		nearbyPlayer.Username = "Nearby";
		nearbyPlayer.SendBinaryPacket = [](const std::vector<uint8_t>& packet)
		{
			ChatMessage incoming;
			std::string error;
			if (Homec::Chat::TryDeserializeChatMessage(packet, true, incoming, &error))
			{
				std::cout << "Nearby player received [" << Homec::Chat::ToString(incoming.Channel)
						  << "] from=" << incoming.SenderId
						  << " message='" << incoming.Message << "'" << std::endl;
			}
		};

		ClientSession farPlayer;
		farPlayer.PlayerId = 1003;
		farPlayer.ConnectionId = 5003;
		farPlayer.MapId = 1;
		farPlayer.ChannelId = 1;
		farPlayer.X = 200.0f;
		farPlayer.Y = 0.0f;
		farPlayer.Z = 200.0f;
		farPlayer.Username = "FarAway";
		farPlayer.SendBinaryPacket = [](const std::vector<uint8_t>& packet)
		{
			ChatMessage incoming;
			std::string error;
			if (Homec::Chat::TryDeserializeChatMessage(packet, true, incoming, &error))
			{
				std::cout << "Far player unexpectedly received [" << Homec::Chat::ToString(incoming.Channel)
						  << "] from=" << incoming.SenderId
						  << " message='" << incoming.Message << "'" << std::endl;
			}
		};

		chatService.RegisterSession(sender);
		chatService.RegisterSession(nearbyPlayer);
		chatService.RegisterSession(farPlayer);

		const std::vector<uint8_t> clientPacket = Homec::GameClient::BuildChatPacket(
			ChatChannel::Local,
			0,
			"selam");

		TcpPacketReader reader;
		if (!clientPacket.empty())
		{
			const size_t splitPoint = clientPacket.size() / 2;
			reader.AppendData(clientPacket.data(), splitPoint);
			reader.AppendData(clientPacket.data() + splitPoint, clientPacket.size() - splitPoint);
		}

		std::vector<uint8_t> fullPacket;
		while (reader.TryReadPacket(fullPacket))
		{
			chatService.HandleIncomingChatMessage(sender, fullPacket);
		}
	}
}

void RunChatExampleUsage()
{
	ExampleClientSideBuild();
	ExampleServerSideReadAndBroadcast();
}
