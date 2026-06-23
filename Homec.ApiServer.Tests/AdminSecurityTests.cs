using System.IdentityModel.Tokens.Jwt;
using System.Reflection;
using System.Security.Claims;
using Homec.ApiServer.Controllers;
using Homec.ApiServer.Services;
using Microsoft.AspNetCore.Authorization;

namespace Homec.ApiServer.Tests;

public sealed class AdminSecurityTests
{
    private static readonly Type[] AdminControllerTypes =
    [
        typeof(AdminController),
        typeof(AdminSkillsController),
        typeof(AdminMonstersController),
        typeof(AdminDebugController)
    ];

    [Fact]
    public void AdminControllersRequireAdminRole()
    {
        foreach (var controllerType in AdminControllerTypes)
        {
            var authorize = controllerType.GetCustomAttributes<AuthorizeAttribute>(inherit: true).ToArray();

            Assert.Contains(authorize, attr => attr.Roles == "admin");
            Assert.Empty(controllerType.GetCustomAttributes<AllowAnonymousAttribute>(inherit: true));
        }
    }

    [Fact]
    public void AdminControllersDoNotExposeAnonymousActions()
    {
        foreach (var controllerType in AdminControllerTypes)
        {
            var anonymousActions = controllerType
                .GetMethods(BindingFlags.Instance | BindingFlags.Public | BindingFlags.DeclaredOnly)
                .Where(method => method.GetCustomAttributes<AllowAnonymousAttribute>(inherit: true).Any())
                .Select(method => $"{controllerType.Name}.{method.Name}")
                .ToArray();

            Assert.Empty(anonymousActions);
        }
    }

    [Fact]
    public void JwtServiceAddsAdminRoleOnlyWhenRequested()
    {
        var service = new JwtService(
            "0123456789abcdef0123456789abcdef",
            "homec-tests",
            "homec-tests",
            expirationMinutes: 60);

        var adminToken = new JwtSecurityTokenHandler().ReadJwtToken(
            service.GenerateToken(1, "admin", isAdmin: true));
        var playerToken = new JwtSecurityTokenHandler().ReadJwtToken(
            service.GenerateToken(2, "player", isAdmin: false));

        Assert.Contains(adminToken.Claims, claim =>
            claim.Type == ClaimTypes.Role && claim.Value == "admin");
        Assert.DoesNotContain(playerToken.Claims, claim =>
            claim.Type == ClaimTypes.Role);
    }
}
