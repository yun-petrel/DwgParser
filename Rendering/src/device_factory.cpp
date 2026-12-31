#include "dwg/rendering/device_factory.hpp"

#include <memory>

namespace dwg::rendering {

std::unique_ptr<SvgDevice> CreateSvgDevice(const RenderOptions& options) {
    auto dev = std::make_unique<SvgDevice>();
    dev->SetDarkBackground(options.dark);
    dev->SetPointMarker(PointMarkerFromPdmode(options.point_mode));
    return dev;
}

std::unique_ptr<PdfDevice> CreatePdfDevice(const RenderOptions& options) {
    auto dev = std::make_unique<PdfDevice>();
    dev->SetDarkBackground(options.dark);
    dev->SetPointMarker(PointMarkerFromPdmode(options.point_mode));
    dev->SetCompression(options.pdf_compress);
    return dev;
}

std::unique_ptr<RasterDevice> CreateRasterDevice(int width, int height,
                                                 const RenderOptions& options) {
    auto dev = std::make_unique<RasterDevice>(width, height);
    dev->SetDarkBackground(options.dark);
    dev->SetPointMarker(PointMarkerFromPdmode(options.point_mode));
    dev->SetLineweightDisplay(options.lineweight_display);
    return dev;
}

}
