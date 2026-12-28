/*
 * gui_main_input.h - event loop, serial drain and keyboard and mouse ring polling.
 *
 * Verbatim split from gui_hw.c; included only inside gui_main in gui_hw.c. Not standalone: uses gui_main notify locals.
 */
#ifndef GUI_MAIN_INPUT_H
#define GUI_MAIN_INPUT_H

    /* 4. Event loop: WAIT for IRQ notify bits, poll rings */
    for (;;)
    {
        long notify = u_wait();
        int mouse_moved = 0;

        if (notify & SERIAL_IRQ_BIT && serial_kbd_ready)
        {
            __asm__ volatile("fence iorw,iorw" ::: "memory");
            serial_input_drain();
            __asm__ volatile("fence iorw,iorw" ::: "memory");
        }

        if (notify & KBD_IRQ_BIT && kbd_ready)
        {
            __asm__ volatile("fence iorw,iorw" ::: "memory");
            int recycled = 0;
            int queue_error = 0;
            for (;;)
            {
                uint16_t desc_id;
                int state = virtio_input_next(&kbd_ring, 16, &desc_id);
                if (state == 0)
                    break;
                if (state < 0)
                {
                    queue_error = 1;
                    break;
                }
                gui_input_event(&kbd_ring.events[desc_id], &mouse_moved);
                if (!virtio_input_recycle(&kbd_ring, 16, desc_id))
                {
                    queue_error = 1;
                    break;
                }
                recycled++;
            }
            __asm__ volatile("fence iorw,iorw" ::: "memory");
            if (queue_error)
            {
                /* R1.4: the leaf is READ-ONLY, so we cannot write STATUS here
                 * (that store would fault and park us). Just stop polling. */
                kbd_ready = 0;
            }
            else if (recycled)
            {
                virtio_input_notify(&kbd_ring);
            }
            else
            {
                virtio_input_ack(&kbd_ring);
            }
        }

        if (notify & MOUSE_IRQ_BIT && mouse_ready)
        {
            __asm__ volatile("fence iorw,iorw" ::: "memory");
            int recycled = 0;
            int queue_error = 0;
            for (;;)
            {
                uint16_t desc_id;
                int state = virtio_input_next(&mouse_ring, 16, &desc_id);
                if (state == 0)
                    break;
                if (state < 0)
                {
                    queue_error = 1;
                    break;
                }
                gui_input_event(&mouse_ring.events[desc_id], &mouse_moved);
                if (!virtio_input_recycle(&mouse_ring, 16, desc_id))
                {
                    queue_error = 1;
                    break;
                }
                recycled++;
            }
            __asm__ volatile("fence iorw,iorw" ::: "memory");
            if (queue_error)
            {
                /* R1.4: READ-ONLY leaf - no STATUS write (would park us). */
                mouse_ready = 0;
            }
            else if (recycled)
            {
                virtio_input_notify(&mouse_ring);
            }
            else
            {
                virtio_input_ack(&mouse_ring);
            }
        }

#endif /* GUI_MAIN_INPUT_H */
