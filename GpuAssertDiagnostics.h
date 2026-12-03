#pragma once

#include "Resource/Material/ShaderStructures.h"

#include "CommonTypes.h"
#include "StringUtil.h"
#include <cstdint>
#include <mutex>

namespace DK
{
    dk_inline std::mutex& gpuAssertFileMutex()
    {
        static std::mutex mutex;
        return mutex;
    }
    dk_inline DKHashMap<uint32, DKString>& gpuAssertFiles()
    {
        static DKHashMap<uint32, DKString> files;
        return files;
    }
    dk_inline void normalizeGpuAssertPath(DKString& path)
    {
        for (char& c : path)
            if (c == '\\')
                c = '/';
    }

    dk_inline uint32_t registerGpuAssertFile(DKString path)
    {
        normalizeGpuAssertPath(path);
        const uint64 pathHash = StringUtil::hash(path);
        const uint32 fileId = static_cast<uint32>(pathHash ^ (pathHash >> 32));
        DK_ASSERT_LOG(fileId != 0, "GPUASSERT file ID is reserved: %s", path.c_str());
        const std::lock_guard<std::mutex> lock(gpuAssertFileMutex());
        DKHashMap<uint32, DKString>& files = gpuAssertFiles();
        const DKHashMap<uint32, DKString>::const_iterator file = files.find(fileId);
        if (file != files.end())
        {
            DK_ASSERT_LOG(file->second == path, "GPUASSERT file ID collision: %s and %s", file->second.c_str(), path.c_str());
            return file->second == path ? fileId : 0;
        }
        files.try_emplace(fileId, DK::move(path));
        return fileId;
    }
    dk_inline DKString gpuAssertFilePath(uint32_t fileId)
    {
        const std::lock_guard<std::mutex> lock(gpuAssertFileMutex());
        const DKHashMap<uint32, DKString>& files = gpuAssertFiles();
        const DKHashMap<uint32, DKString>::const_iterator file = files.find(fileId);
        return file != files.end() ? file->second : "<unknown GPU assert file>";
    }
    dk_inline DKString formatGpuAssert(const GpuAssertRecord& record)
    {
        DKString details;
        if (record._dataType == GpuAssertDataType::Float4)
        {
            float data[4];
            DK::memcpy(data, record._data, sizeof(data));
            if (StringUtil::format(details, "): GPU assertion failed. float4(%.9g, %.9g, %.9g, %.9g)"
                " [0x%08X, 0x%08X, 0x%08X, 0x%08X]\n",
                data[0], data[1], data[2], data[3],
                record._data[0], record._data[1], record._data[2], record._data[3]) == false)
            {
                return {};
            }
        }
        else
        {
            if (StringUtil::format(details, "): GPU assertion failed. uint4(%u, %u, %u, %u)"
                " [0x%08X, 0x%08X, 0x%08X, 0x%08X]\n",
                record._data[0], record._data[1], record._data[2], record._data[3],
                record._data[0], record._data[1], record._data[2], record._data[3]) == false)
            {
                return {};
            }
        }
        return gpuAssertFilePath(record._fileId) + "(" + StringUtil::toString(record._sourceLine) + details;
    }

}
