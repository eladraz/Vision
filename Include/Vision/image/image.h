/*
 * Copyright (c) 2000-2007, Elad Raz. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * Redistributions of source code must retain the above copyright notice,
 * this list of conditions and the following disclaimer.
 *
 * Redistributions in binary form must reproduce the above copyright notice,
 * this list of conditions and the following disclaimer in the documentation
 * and/or other materials provided with the distribution.
 *
 * Neither the name of the copyright holder nor the names of its contributors
 * may be used to endorse or promote products derived from this software
 * without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE
 */


#ifndef __TBA_STL_VISION_IMAGE_IMAGE_H
#define __TBA_STL_VISION_IMAGE_IMAGE_H

/*
 * image.h
 *
 * Defines the Image concept. An image is a memory struct which contains a
 * number of lines, each line contains a number of pixels. Each pixel has a
 * COLOR which can be grayscale or a number of color levels, and each can have
 * a different number of bits per pixel (1, 2, 4, 8, 16, 24 or 32).
 *
 * Pixels are packed the way BMP files pack them: 1, 2 and 4 bits per pixel
 * images store the first pixel in the most significant bits of a byte, and
 * 16, 24 and 32 bits per pixel images store the pixel as little endian.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/operators.h"
#include "Vision/image/imageSpec.h"

/*
 * cImage
 *
 * The class supports manipulation of the global image representation. The
 * global image format is declared in the 'GwsImageSpec' class.
 *
 * Coordinates are always logical: row 0 is the top of the image, regardless
 * of 'imageDirection'.
 */
class cImage : public GwsImageSpec
{
public:
    /*
     * Constructor.
     * Create an empty image. The image sizes are initialized to zero.
     */
    cImage();

    /*
     * Forward declaration of iterator and pixel classes.
     */
    class iterator;
    class pixel;

    // Pixels functions

    /*
     * Return the value of a pixel. The returned pixel is packed into a 32bit
     * variable. The format of the pixel depends on the image attributes.
     *
     * For example an 8bit palette table image pixel is returned as the index
     * into the palette table, padded with zeros. The application should take
     * the lower 8 bits and look them up in the palette table to get the color
     * of the pixel.
     *
     * NOTE: This version of getPixel doesn't know how to handle compressed
     *       images.
     *
     * RECOMMENDATION:
     *   For performance, large image manipulation should be done with an
     *   iterator instead of this function.
     *
     * x - The x axis location of the pixel
     * y - The y axis location of the pixel
     *
     * Throws an exception if the location is invalid.
     */
    pixelFormat getPixel(uint32 x, uint32 y) const;

    /*
     * Return the pixel value as a color. Translates the color using the
     * palette table if needed, or returns the true-color representation.
     *
     * x    - The x axis location of the pixel
     * y    - The y axis location of the pixel
     * rgba - Will be filled with the pixel color. If the alpha channel does
     *        not exist it is filled with zero.
     *
     * Throws an exception if the location is invalid.
     */
    void getPixel(uint32 x, uint32 y, color& rgba) const;

    /*
     * Translates a pixel value to its color representation. Uses the palette
     * table for palette images. For true-color images extracts the bits of
     * each of the channels and scales them to 0..255.
     *
     * value - The image formatted pixel packed value.
     * rgba  - Will be filled with the pixel color. If the alpha channel does
     *         not exist it is filled with zero.
     *
     * Throws an exception if the image bit depth is not one of the standard
     * values (1,2,4,8,16,24,32 bits per pixel), or the value is not in the
     * palette table.
     */
    void translatePixel(pixelFormat value, color& rgba) const;

    /*
     * Change the pixel value.
     *
     * x     - The x axis location of the pixel
     * y     - The y axis location of the pixel
     * value - The packed value of the pixel (see getPixel).
     *
     * Throws an exception if the location is invalid.
     */
    void putPixel(uint32 x, uint32 y, pixelFormat value);

    /*
     * Change the pixel value using a color. The color is packed according to
     * the image depth: true-color images (16, 24 and 32 bits per pixel) store
     * the channels selected by the palRed/Green/Blue/Alpha masks (the alpha
     * channel is ignored when the image has none). Palette images (1, 2, 4
     * and 8 bits per pixel) store the index of the palette entry nearest to
     * the color, by the squared distance of the red, green and blue channels.
     * The first entry wins on a tie.
     *
     * x    - The x axis location of the pixel
     * y    - The y axis location of the pixel
     * rgba - The color to store.
     *
     * Throws an exception if the location is invalid, the image is compressed,
     * or the palette image has an empty palette.
     */
    void putPixel(uint32 x, uint32 y, const color& rgba);

    /*
     * Scale the image to a new size using nearest neighbor sampling. The
     * depth, the palette, the true-color masks and the direction of the image
     * are kept. The lines of the new image are aligned to 4 bytes, the same as
     * BMP files. Extra data of the image is discarded.
     *
     * newWidth  - The new number of pixels per line.
     * newHeight - The new number of lines.
     *
     * Throws out-of-memory exception. Throws an exception if the image is
     * empty, or if it has zero width or height while the new size is not empty.
     */
    void resize(uint32 newWidth, uint32 newHeight);

    /*
     * Returns a pointer to the first byte of the logical line 'y' (0 is the
     * top of the image, regardless of 'imageDirection').
     *
     * Throws an exception if 'y' is invalid.
     */
    uint8* getLine(uint32 y);
    const uint8* getLine(uint32 y) const;

    // Operators

    /*
     * Copy all the data from another image. The data are not copied by
     * reference but duplicated.
     */
    cImage& operator = (const cImage& other);

    // Image plays

    /*
     * Create an image with the following attributes: size, bit count and line
     * alignment. The direction of the image is set to top-down (normal
     * direction). For 1,2,4,8 bits per pixel images the palette table is a
     * gray-scale ramp.
     *
     * The image is not compressed.
     *
     * width  - The width of the new image
     * height - The height of the new image
     * depth  - The bit count of the image (1,2,4,8,16,24 or 32).
     * align  - The alignment of the lines in bytes. For example, in BMP files
     *          the line alignment is a multiple of 4 bytes.
     * initData - true for creating the 'imageBits' (zeroed) and the palette
     *            table. If false, both are left empty.
     *
     * Throws out-of-memory exception and invalid depth exception.
     */
    void createNewImage(uint32 width,
                        uint32 height,
                        uint8  depth,
                        uint8  align = 1,
                        bool   initData = true);

    // Iterators.

    /*
     * Return an iterator to the beginning of the image (top-left pixel).
     */
    iterator begin();

    /*
     * Return an iterator to the position past the last pixel of the image.
     * Dereferencing it throws an exception.
     */
    iterator end();

    /*
     * Return an iterator to a position inside the image.
     *
     * x - The x axis location of the pixel
     * y - The y axis location of the pixel
     *
     * Throws an exception if the location is invalid.
     */
    iterator at(uint32 x, uint32 y);

    /*
     * iterator class
     *
     * Provides a simple and fast way to scan the entire image. By getting an
     * iterator to the beginning of the image and advancing it, the bit mapping
     * of the image is avoided. The iteration is row by row, from top to bottom.
     * To access the pixel information (pixelFormat) a special class called
     * 'pixel' is returned by 'value()'.
     */
    class iterator
    {
    public:
        /*
         * Copy constructor. Copy the iterator data.
         */
        iterator(const iterator& other);

        /*
         * Advance the iterator by one pixel (to the next element).
         */
        void next();

        /*
         * Set the iterator back to the previous element.
         */
        void prev();

        /*
         * Compare operator. Return true if both iterators point to the same
         * pixel of the same image.
         */
        bool operator == (const iterator& other) const;

        /*
         * Assignment operator. Copy the position of an iterator to this one.
         */
        iterator& operator = (const iterator& other);

        /*
         * Compare operator. Checks if this iterator points to an earlier
         * position inside the image (top to bottom, left to right).
         */
        bool operator < (const iterator& other) const;

        /*
         * Return the pixel the iterator points to. Use the returned object to
         * read or change the pixel value.
         */
        pixel value();

        /*
         * Implement operator >, !=, >=, <=
         */
        MAKE_SIMPLE_OPERATORS(iterator);

        /*
         * Implement the two operators ++ and the two operators --.
         */
        MAKE_INCREASE_OPERATORS(iterator);

    private:
        // The image is the owner of the iterator
        friend class cImage;
        // The pixel reads the iterator location
        friend class pixel;

        /*
         * Constructor. Creates an iterator for a pixel. This is private since
         * only the cImage class should calculate the location.
         *
         * image  - The image the iterator belongs to.
         * row    - The logical line (0 is the top line).
         * column - The pixel index inside the line.
         */
        iterator(cImage* image, uint32 row, uint32 column);

        // Members

        // Pointer to the image
        cImage* m_image;

        // The logical line of the pixel
        uint32 m_row;

        // The pixel index inside the line
        uint32 m_column;
    };

    /*
     * class pixel
     *
     * A pixel of the image, returned by the iterator. Supports the 1,2,4,8,16,
     * 24 and 32 bits per pixel images.
     */
    class pixel
    {
    public:
        /*
         * Change the value of the pixel.
         */
        pixel& operator = (pixelFormat pixelValue);

        /*
         * Retrieve the packed value of the pixel.
         */
        pixelFormat value() const;

        /*
         * Get the four-channel representation of the pixel value.
         *
         * rgba - Will be filled with the color of the pixel.
         *
         * Throws an exception for an invalid bit depth.
         */
        void rgba(color& rgba) const;

    private:
        // The iterator creates the pixel
        friend class iterator;

        /*
         * Constructor, builds a pixel object at (row,column) of the image.
         */
        pixel(cImage* image, uint32 row, uint32 column);

        // The byte within the image that contains the first bit of the pixel
        uint8* m_position;

        // The bit position of the pixel within that byte (0 is the MSB)
        uint8 m_bitPosition;

        // The parent image
        cImage* m_image;
    };
};

#endif // __TBA_STL_VISION_IMAGE_IMAGE_H
