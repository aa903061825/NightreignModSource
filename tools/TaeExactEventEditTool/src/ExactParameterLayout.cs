using System;
using System.IO;
using System.Linq;
using SoulsFormats;

namespace EldenNR;

// SoulsFormats pads event data to 16 bytes but starts the first event directly
// after the 24-byte header array. An odd header-count change can therefore add
// eight bytes to the first event's parsed payload. Put that padding in the
// unreferenced gap before its data instead, without relocating any other data.
public static class ExactTaeParameterLayout
{
    public static byte[] Write(TAE expected)
    {
        byte[] bytes = expected.Write();
        if (expected.Format != TAE.TAEFormat.SDT || expected.BigEndian || bytes[7] != 0xFF)
            throw new InvalidDataException("Exact parameter layout supports little-endian 64-bit SDT TAE only.");
        var parsed = TAE.Read(bytes);
        int count = BitConverter.ToInt32(bytes, 0x54);
        long table = BitConverter.ToInt64(bytes, 0x58);
        if (count != expected.Animations.Count || parsed.Animations.Count != count)
            throw new InvalidDataException("TAE animation count differs.");
        for (int i = 0; i < count; i++)
        {
            var want = expected.Animations[i]; var got = parsed.Animations[i];
            long entry = checked(table + i * 16L);
            if (Read64(bytes, entry) != want.ID || got.ID != want.ID || got.Events.Count != want.Events.Count)
                throw new InvalidDataException("TAE animation/event identity differs.");
            if (want.Events.Count == 0) continue;
            byte[] payload = want.Events[0].GetParameterBytes(false);
            byte[] actual = got.Events[0].GetParameterBytes(false);
            if (actual.SequenceEqual(payload)) continue;
            if (actual.Length != payload.Length + 8 || !actual.Take(payload.Length).SequenceEqual(payload) || actual.Skip(payload.Length).Any(b => b != 0))
                throw new InvalidDataException($"Unexpected first-event serialization difference in {want.ID}.");
            long body = Read64(bytes, entry + 8);
            long headers = Read64(bytes, body);
            if (BitConverter.ToInt32(bytes, checked((int)body + 32)) != want.Events.Count)
                throw new InvalidDataException("TAE layout event count differs.");
            long data = Read64(bytes, headers + 16);
            long parameters = Read64(bytes, data + 8);
            long limit = want.Events.Count > 1 ? Read64(bytes, headers + 24 + 16) : Read64(bytes, body + 8);
            if (data != headers + want.Events.Count * 24L || parameters != data + 16 || parameters + actual.Length != limit || (data & 7) != 0)
                throw new InvalidDataException($"Unexpected first-event header/data layout: anim={want.ID}, headers={headers}, count={want.Events.Count}, data={data}, parameters={parameters}, limit={limit}, payload={payload.Length}, actual={actual.Length}.");
            Buffer.BlockCopy(bytes, checked((int)data), bytes, checked((int)data + 8), checked(16 + payload.Length));
            Array.Clear(bytes, checked((int)data), 8);
            Put64(bytes, headers + 16, data + 8);
            Put64(bytes, data + 16, parameters + 8);
        }
        var readback = TAE.Read(bytes);
        for (int i = 0; i < count; i++)
            for (int j = 0; j < expected.Animations[i].Events.Count; j++)
            {
                var want = expected.Animations[i].Events[j]; var got = readback.Animations[i].Events[j];
                if (want.Type != got.Type || want.Unk04 != got.Unk04 ||
                    BitConverter.SingleToInt32Bits(want.StartTime) != BitConverter.SingleToInt32Bits(got.StartTime) ||
                    BitConverter.SingleToInt32Bits(want.EndTime) != BitConverter.SingleToInt32Bits(got.EndTime) ||
                    !want.GetParameterBytes(false).SequenceEqual(got.GetParameterBytes(false)))
                    throw new InvalidDataException($"Exact event readback failed: {expected.Animations[i].ID} #{j}.");
            }
        return bytes;
    }
    private static long Read64(byte[] bytes, long at) => BitConverter.ToInt64(bytes, checked((int)at));
    private static void Put64(byte[] bytes, long at, long value) => Buffer.BlockCopy(BitConverter.GetBytes(value), 0, bytes, checked((int)at), 8);
}
