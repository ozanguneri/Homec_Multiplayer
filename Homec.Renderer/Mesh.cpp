#include <DirectXMath.h>
#include "Homec/Renderer/Mesh.h"

using namespace DirectX;
using namespace Homec::Renderer;

bool Mesh::InitializeCube(ID3D11Device* device)
{
    // 24 vertex: her yüz için 4 ayrı vertex (doğru normal için zorunlu)
    Vertex vertices[] =
    {
        // FRONT FACE (Z = +1), Normal: (0, 0, 1)
        {{-1, -1,  1}, {0, 0, 1}, {1, 1, 1, 1}, {0, 1}},
        {{-1,  1,  1}, {0, 0, 1}, {1, 1, 1, 1}, {0, 0}},
        {{ 1,  1,  1}, {0, 0, 1}, {1, 1, 1, 1}, {1, 0}},
        {{ 1, -1,  1}, {0, 0, 1}, {1, 1, 1, 1}, {1, 1}},

        // BACK FACE (Z = -1), Normal: (0, 0, -1)
        {{ 1, -1, -1}, {0, 0, -1}, {1, 1, 1, 1}, {0, 1}},
        {{ 1,  1, -1}, {0, 0, -1}, {1, 1, 1, 1}, {0, 0}},
        {{-1,  1, -1}, {0, 0, -1}, {1, 1, 1, 1}, {1, 0}},
        {{-1, -1, -1}, {0, 0, -1}, {1, 1, 1, 1}, {1, 1}},

        // TOP FACE (Y = +1), Normal: (0, 1, 0)
        {{-1,  1,  1}, {0, 1, 0}, {1, 1, 1, 1}, {0, 1}},
        {{-1,  1, -1}, {0, 1, 0}, {1, 1, 1, 1}, {0, 0}},
        {{ 1,  1, -1}, {0, 1, 0}, {1, 1, 1, 1}, {1, 0}},
        {{ 1,  1,  1}, {0, 1, 0}, {1, 1, 1, 1}, {1, 1}},

        // BOTTOM FACE (Y = -1), Normal: (0, -1, 0)
        {{-1, -1, -1}, {0, -1, 0}, {1, 1, 1, 1}, {0, 1}},
        {{-1, -1,  1}, {0, -1, 0}, {1, 1, 1, 1}, {0, 0}},
        {{ 1, -1,  1}, {0, -1, 0}, {1, 1, 1, 1}, {1, 0}},
        {{ 1, -1, -1}, {0, -1, 0}, {1, 1, 1, 1}, {1, 1}},

        // RIGHT FACE (X = +1), Normal: (1, 0, 0)
        {{ 1, -1,  1}, {1, 0, 0}, {1, 1, 1, 1}, {0, 1}},
        {{ 1,  1,  1}, {1, 0, 0}, {1, 1, 1, 1}, {0, 0}},
        {{ 1,  1, -1}, {1, 0, 0}, {1, 1, 1, 1}, {1, 0}},
        {{ 1, -1, -1}, {1, 0, 0}, {1, 1, 1, 1}, {1, 1}},

        // LEFT FACE (X = -1), Normal: (-1, 0, 0)
        {{-1, -1, -1}, {-1, 0, 0}, {1, 1, 1, 1}, {0, 1}},
        {{-1,  1, -1}, {-1, 0, 0}, {1, 1, 1, 1}, {0, 0}},
        {{-1,  1,  1}, {-1, 0, 0}, {1, 1, 1, 1}, {1, 0}},
        {{-1, -1,  1}, {-1, 0, 0}, {1, 1, 1, 1}, {1, 1}},
    };

    UINT indices[] =
    {
         0,  1,  2,   0,  2,  3,  // front
         4,  5,  6,   4,  6,  7,  // back
         8,  9, 10,   8, 10, 11,  // top
        12, 13, 14,  12, 14, 15,  // bottom
        16, 17, 18,  16, 18, 19,  // right
        20, 21, 22,  20, 22, 23,  // left
    };
    m_IndexCount = _countof(indices);

    D3D11_BUFFER_DESC vbd{};
    vbd.Usage = D3D11_USAGE_DEFAULT;
    vbd.ByteWidth = sizeof(Vertex) * _countof(vertices);
    vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;

    D3D11_SUBRESOURCE_DATA vData{};
    vData.pSysMem = vertices;
    device->CreateBuffer(&vbd, &vData, &m_VertexBuffer);

    D3D11_BUFFER_DESC ibd{};
    ibd.Usage = D3D11_USAGE_DEFAULT;
    ibd.ByteWidth = sizeof(UINT) * _countof(indices);
    ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;

    D3D11_SUBRESOURCE_DATA iData{};
    iData.pSysMem = indices;
    device->CreateBuffer(&ibd, &iData, &m_IndexBuffer);

    return true;
}

void Mesh::Draw(ID3D11DeviceContext* context) const
{
    UINT stride = sizeof(Vertex);
    UINT offset = 0;
    context->IASetVertexBuffers(0, 1, m_VertexBuffer.GetAddressOf(), &stride, &offset);
    context->IASetIndexBuffer(m_IndexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);
    // IASetPrimitiveTopology is set once in PrepareScene()
    context->DrawIndexed(m_IndexCount, 0, 0);
}
