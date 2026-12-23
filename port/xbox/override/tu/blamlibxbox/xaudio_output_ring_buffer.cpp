// blamlibxbox/xaudio_output_ring_buffer.obj: from the records 0x2f8a40 0x2f8ae8 0x2f8bc0
// @flags /TP /O2
#include <xtl.h>
#include <xaudio.h>
#include "sound/xenon/dsp/xaudio_output_ring_buffer.h"
#include "cseries/runtime_state.h"

__forceinline void c_xaudio_output_ring_buffer::reset()
{
    for (unsigned long ring_index = 0; ring_index < k_xaudio_ring_count; ring_index++)
        memset(m_rings[ring_index].get_elements(), 0, m_rings[ring_index].get_total_element_size());
}

__forceinline void c_xaudio_output_ring_buffer::register_engine_callbacks()
{
    XAudioRegisterEngineCallback(XAUDIOENGINECALLBACKTYPE_FRAMESTART, xaudio_frame_start_callback, this, &m_callback_handle);
}

// @address 0x2f8a40 ?initialize@c_xaudio_output_ring_buffer@@QAAXPBDJ@Z
void c_xaudio_output_ring_buffer::initialize(const char *name, long ring_count)
{
    m_ring_count = ring_count;
    c_static_array<float, k_xaudio_frame_size> *ring_buffer_raw_data = (c_static_array<float, k_xaudio_frame_size> *)::runtime_state_malloc(
        "", "", ring_count * sizeof(c_static_array<float, k_xaudio_frame_size>) * k_xaudio_ring_count);
    m_current_ring_index = 0;
    for (unsigned long ring_index = 0; ring_index < k_xaudio_ring_count; ring_index++)
        m_rings[ring_index] = make_wrapped_array(ring_buffer_raw_data + ring_index * ring_count, ring_count);
    reset();
    register_engine_callbacks();
}

// (build 94) Whether any samples were ever added to a ring: until then both hold the silence reset() wrote, and the
// frame's callback need not clear the next one again. The console never adds any: its engine runs no effects, only the
// voices of the map's sounds (port/sdk/audio/xaudio_engine.cpp, g_keep_time_only).
static volatile bool g_ring_samples_added;

// @address 0x2f8ae8 ?accumulate_current_frame_output@c_xaudio_output_ring_buffer@@QBAXJV?$c_wrapped_array@$$CBM@@@Z
void c_xaudio_output_ring_buffer::accumulate_current_frame_output(long channel, c_wrapped_array<const float> samples) const
{
    if (m_next_ring && m_next_ring->valid_index(channel))
    {
        g_ring_samples_added = true;
        float *dest = (*m_next_ring)[channel].get_elements();
        const float *src = samples.begin();
        for (long i = 0; i < k_xaudio_frame_size; ++i)
            dest[i] += src[i];
    }
}

// @address 0x2f8bc0 ?xaudio_frame_start_callback@c_xaudio_output_ring_buffer@@CAXPAX@Z
void c_xaudio_output_ring_buffer::xaudio_frame_start_callback(void *context)
{
    c_xaudio_output_ring_buffer *ring_buffer = (c_xaudio_output_ring_buffer *)context;
    if (g_ring_samples_added)
    {
        ring_buffer->update_on_frame_start();
        return;
    }
    // (update_on_frame_start but for its memset)
    long next_ring_index = (ring_buffer->m_current_ring_index + 1) % ring_buffer->m_rings.get_count();
    ring_buffer->m_current_ring = &ring_buffer->m_rings[ring_buffer->m_current_ring_index];
    ring_buffer->m_next_ring = &ring_buffer->m_rings[next_ring_index];
    ring_buffer->m_current_ring_index = next_ring_index;
}
