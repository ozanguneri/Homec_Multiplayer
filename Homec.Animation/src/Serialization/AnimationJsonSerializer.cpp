#include "AnimationJsonSerializer.h"

#include <fstream>
#include <iomanip>

namespace Homec::Animation::Serialization
{
    namespace
    {
        void WriteVec3(std::ostream& out, Vec3 value)
        {
            out << "[" << value.x << "," << value.y << "," << value.z << "]";
        }

        void WriteQuat(std::ostream& out, Quat value)
        {
            out << "[" << value.x << "," << value.y << "," << value.z << "," << value.w << "]";
        }
    }

    bool ExportClipJson(const AnimationClip& clip, const Skeleton& skeleton, const std::string& path)
    {
        std::ofstream out(path, std::ios::binary);
        if (!out)
        {
            return false;
        }

        out << std::fixed << std::setprecision(6);
        out << "{\n";
        out << "  \"clipName\": \"" << clip.name << "\",\n";
        out << "  \"duration\": " << clip.durationSeconds << ",\n";
        out << "  \"fps\": " << clip.ticksPerSecond << ",\n";
        out << "  \"bones\": [\n";
        for (size_t i = 0; i < clip.tracks.size(); ++i)
        {
            const BoneTrack& track = clip.tracks[i];
            const std::string boneName = track.boneIndex >= 0 && track.boneIndex < static_cast<int>(skeleton.bones.size())
                ? skeleton.bones[track.boneIndex].name
                : "Unknown";

            out << "    {\n";
            out << "      \"name\": \"" << boneName << "\",\n";
            out << "      \"keys\": [\n";
            const size_t keyCount = track.positionKeys.size();
            for (size_t k = 0; k < keyCount; ++k)
            {
                out << "        { \"time\": " << track.positionKeys[k].time << ", \"position\": ";
                WriteVec3(out, track.positionKeys[k].value);
                out << ", \"rotation\": ";
                WriteQuat(out, k < track.rotationKeys.size() ? track.rotationKeys[k].value : Quat{});
                out << ", \"scale\": ";
                WriteVec3(out, k < track.scaleKeys.size() ? track.scaleKeys[k].value : Vec3{ 1.0f, 1.0f, 1.0f });
                out << " }" << (k + 1 < keyCount ? "," : "") << "\n";
            }
            out << "      ]\n";
            out << "    }" << (i + 1 < clip.tracks.size() ? "," : "") << "\n";
        }
        out << "  ]\n";
        out << "}\n";
        return true;
    }
}
