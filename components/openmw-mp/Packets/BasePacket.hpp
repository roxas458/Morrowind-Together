#ifndef OPENMW_BASEPACKET_HPP
#define OPENMW_BASEPACKET_HPP

#include <cstdint>
#include <cmath>
#include <iterator>
#include <type_traits>
#include <variant>
#include <utility>
#include <components/esm/refid.hpp>
#include <string>
#include <RakNetTypes.h>
#include <BitStream.h>
#include <PacketPriority.h>


namespace ESM { class RefId; struct Cell; struct ActiveEffect; struct ENAMstruct; }

namespace mwmp
{
    class BasePacket
    {
    public:
        explicit BasePacket(RakNet::RakPeerInterface *peer);

        virtual ~BasePacket() = default;

        virtual void Packet(RakNet::BitStream *newBitstream, bool send);
        virtual uint32_t Send(bool toOtherPlayers = true);
        virtual uint32_t Send(RakNet::AddressOrGUID destination);
        virtual void Read();

        void setGUID(RakNet::RakNetGUID newGuid);
        RakNet::RakNetGUID getGUID();

        void SetReadStream(RakNet::BitStream *bitStream);
        void SetSendStream(RakNet::BitStream *bitStream);
        void SetStreams(RakNet::BitStream *inStream, RakNet::BitStream *outStream);
        virtual uint32_t RequestData(RakNet::RakNetGUID targetGuid);

        static inline uint32_t headerSize()
        {
            return static_cast<uint32_t>(1 + RakNet::RakNetGUID::size()); // packetID + RakNetGUID (uint64_t)
        }

        uint8_t GetPacketID() const
        {
            return packetID;
        }

        bool isPacketValid() const
        {
            return packetValid;
        }

    protected:
        // Explicit codecs: never serialize process-local RefId storage as raw bytes.
        bool RW(ESM::RefId &id, bool write, bool compress = false);
        bool RWCell(ESM::Cell &cell, bool write);
        template<class Effect>
        bool RWActiveEffect(Effect& effect, bool write)
        {
            if (!packetValid || !bs) return packetValid = false;
            Effect value{};
            if (write) value = effect;
            if (!RW(value.mEffectId, write) || value.mEffectId.empty())
                return packetValid = false;
            // RefNum-valued summon arguments need global reference authority first.
            // Accept only record-ID arguments, including empty.
            std::uint8_t kind = 0;
            if (write && !std::holds_alternative<ESM::RefId>(value.mArg))
                return packetValid = false;
            if (!RW(kind, write) || kind != 0) return packetValid = false;
            ESM::RefId arg;
            if (write) arg = std::get<ESM::RefId>(value.mArg);
            if (!RW(arg, write)) return false;
            value.mArg = arg;
            if (!RW(value.mMagnitude, write) || !RW(value.mMinMagnitude, write)
                || !RW(value.mMaxMagnitude, write) || !RW(value.mDuration, write)
                || !RW(value.mTimeLeft, write) || !RW(value.mEffectIndex, write)
                || !RW(value.mFlags, write))
                return false;
            if (!std::isfinite(value.mMagnitude) || !std::isfinite(value.mMinMagnitude)
                || !std::isfinite(value.mMaxMagnitude) || !std::isfinite(value.mDuration)
                || !std::isfinite(value.mTimeLeft))
                return packetValid = false;
            if (!write) effect = std::move(value);
            return true;
        }
        bool RWRecordEffect(ESM::ENAMstruct &effect, bool write);

        template<class Stat>
        bool RWStat(Stat &stat, bool write)
        {
            using Value = std::remove_cvref_t<decltype(stat.mBase)>;
            Value base{}, mod{}, current{};
            float damage = 0, progress = 0;
            if (write)
            {
                base = stat.mBase; mod = stat.mMod; current = stat.mCurrent;
                damage = stat.mDamage; progress = stat.mProgress;
            }
            if (!RW(base, write) || !RW(mod, write) || !RW(current, write)
                || !RW(damage, write) || !RW(progress, write))
                return false;
            if (!std::isfinite(base) || !std::isfinite(mod) || !std::isfinite(current)
                || !std::isfinite(damage) || !std::isfinite(progress))
                return packetValid = false;
            if (!write)
            {
                stat.mBase = base; stat.mMod = mod; stat.mCurrent = current;
                stat.mDamage = damage; stat.mProgress = progress;
            }
            return true;
        }

        template<class Range>
        bool RWStats(Range &stats, bool write)
        {
            for (auto &stat : stats)
                if (!RWStat(stat, write)) return false;
            return true;
        }

        template<class templateType>
        bool RW(templateType &data, uint32_t size, bool write)
        {
            if (!packetValid || !bs)
                return false;
            if (write)
                bs->Write(data, size);
            else if (!bs->Read(data, size))
                return packetValid = false;
            return true;
        }

        template<class templateType>
        bool RW(templateType &data, bool write, bool compress = 0)
        {
            if (!packetValid || !bs)
                return false;
            if (write)
            {
                if (compress)
                    bs->WriteCompressed(data);
                else
                    bs->Write(data);
                return true;
            }
            else
            {
                const bool ok = compress ? bs->ReadCompressed(data) : bs->Read(data);
                if (!ok) packetValid = false;
                return ok;
            }
        }

        bool RW(bool &data, bool write)
        {
            if (!packetValid || !bs)
                return false;
            if (write)
                bs->Write(data);
            else if (!bs->Read(data))
                return packetValid = false;
            return true;
        }

        const static uint32_t maxStrSize = 64 * 1024; // 64 KiB

        bool RW(std::string &str, bool write, bool compress = false, std::string::size_type maxSize = maxStrSize)
        {
            if (!packetValid || !bs)
                return false;
            bool res = true;
            if (write)
            {
                if (compress)
                    RakNet::RakString::SerializeCompressed(str.substr(0, maxSize).c_str(), bs); // todo: remove extra copy of string
                else
                {
                    RakNet::RakString rstr;
                    rstr.AppendBytes(str.c_str(), str.size() > maxSize ? maxSize : str.size());
                    bs->Write(rstr);
                }
            }
            else
            {
                RakNet::RakString rstr;
                if (compress)
                    res = rstr.DeserializeCompressed(bs);
                else
                    res = bs->Read(rstr);

                if (res)
                {
                    rstr.Truncate(rstr.GetLength() > maxSize ? maxSize : rstr.GetLength());
                    str = rstr.C_String();
                }
                else
                    str = std::string();
            }
            if (!res) packetValid = false;
            return res;
        }

    protected:
        uint8_t packetID;
        PacketReliability reliability;
        PacketPriority priority;
        int8_t orderChannel;
        RakNet::BitStream *bsRead, *bsSend, *bs;
        RakNet::RakPeerInterface *peer;
        RakNet::RakNetGUID guid;
        bool packetValid;
    };
}

#endif //OPENMW_BASEPACKET_HPP
