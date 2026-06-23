namespace Homec.ApiServer.Models;

public record RegisterRequest(string Username, string Email, string Password);

public record LoginRequest(string Username, string Password);

public record LoginResponse(bool Success, string? Token, string? Error, int AccountId = 0, long CharacterId = 0);

public record RegisterResponse(bool Success, string? Error, int AccountId = 0);

public record CharacterInfo(long Id, string Name, int Level, string MapId);

public record CharacterListResponse(bool Success, List<CharacterInfo> Characters);

public record CreateCharacterRequest(string Name, int ServerId, short ClassType = 0);

public record CreateCharacterResponse(bool Success, long CharacterId, string? Error);

public record ApiResponse(bool Success, string? Message);

public record ServerDto(int Id, string Name, string IpAddress, int Port, int Status, int MaxPlayers, int CurrentPlayers);

public record ChannelDto(int Id, int ServerId, int ChannelNo, string Name,
    int MaxPlayers, int CurrentPlayers, int Status, string IpAddress, int Port);

public record ServerListResponse(bool Success, List<ServerDto> Servers);

public record ChannelListResponse(bool Success, List<ChannelDto> Channels);
