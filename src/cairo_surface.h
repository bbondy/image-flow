#pragma once

#include <cairo/cairo.h>
#include <memory>
#include <string>
#include <stdexcept>

void svgPath(cairo_t*, const std::string&);

// Keep the context alive until all pixels have been consumed.
class CairoSurface {
    std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> surface;
    std::unique_ptr<cairo_t, decltype(&cairo_destroy)> context;
public:
    CairoSurface(cairo_format_t format, int width, int height)
        : surface(cairo_image_surface_create(format, width, height), cairo_surface_destroy),
          context(cairo_create(surface.get()), cairo_destroy) {
        check();
    }
    cairo_t* get() const { return context.get(); }
    void check() const {
        const auto status = cairo_status(get());
        if (status != CAIRO_STATUS_SUCCESS) throw std::runtime_error(cairo_status_to_string(status));
    }
    const unsigned char* row(int y) const {
        check();
        cairo_surface_flush(surface.get());
        return cairo_image_surface_get_data(surface.get()) + y * cairo_image_surface_get_stride(surface.get());
    }
};
