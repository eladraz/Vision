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


#ifndef __TBA_STL_VISION_LAYER_H
#define __TBA_STL_VISION_LAYER_H

/*
 * Layer.h
 *
 * Basic database of a single channel (grayscale) layer. To simplify the
 * handling of images, a simple 8bit array which represents a color layer is
 * used, which gives high speed and many capabilities over images.
 *
 * Instead of working over an RGB image, each channel is worked on
 * individually and a single image is created from RGB, RGBA, CMY, HLS etc.
 *
 * This gives great power in bitmap manipulation.
 *
 * Author: Elad Raz <e@eladraz.com>
 */

#include "xStl/types.h"
#include "xStl/operators.h"
#include "xStl/data/sarray.h"

/*
 * The default page size for layers.
 */
#ifndef DEFAULT_PAGE_SIZE
#define DEFAULT_PAGE_SIZE (4 * 1024)
#endif

/*
 * class cLayer
 *
 * Provides the fundamental layer operations, such as creation of a layer
 * (constructors) and iterators. Provides storage for the layer data.
 * The cLayer object is not a reference object. Most of the work over the
 * layer is done with the cLayerObject class.
 *
 * The storage format of the layer is the simplest and easiest to use:
 * the array (m_data - see 'getData()') contains all the pixels brightness as
 * an 8bit array. The length of the array is width*height pixels. The value of
 * the pixel at (x,y) is:
 *    data[y*width + x].
 */
class cLayer
{
public:
    /*
     * Construct new layer.
     *
     * width  - The width of the layer
     * height - The height of the layer
     * imagePageSize - The page size used when the layer storage is resized.
     *
     * Throws out of memory exception.
     */
    cLayer(unsigned int width = 0,
           unsigned int height = 0,
           unsigned int imagePageSize = DEFAULT_PAGE_SIZE);

    /*
     * Copy-constructor. Copy the members of the layer (width,height) and
     * copy the content of the layer.
     */
    cLayer(const cLayer& other);


    // Layer properties functions

    /*
     * Returns the width of the layer. 0 for empty layer.
     */
    unsigned int getWidth() const;

    /*
     * Returns the height of the layer. 0 for empty layer.
     */
    unsigned int getHeight() const;

    /*
     * Return const reference to the raw data of the layer. See the class
     * description for more information about the data packing.
     */
    const cBuffer& getData() const;

    /*
     * Return reference to the raw data of the layer. See the class description
     * for more information about the data packing.
     */
    cBuffer& getData();


    // Layer operation

    /*
     * Change the aspect of the layer without changing its content (the raw
     * bytes are kept, the storage is resized as needed).
     *
     * Throws out of memory exception.
     */
    void reformatImage(unsigned int newWidth, unsigned int newHeight);

    /*
     * Fill out the layer with 'value' as brightness level.
     */
    void fill(BYTE value);


    // Iterator functions
    class iterator;

    /*
     * Returns iterator to the first pixel of the layer.
     */
    iterator begin();

    /*
     * Returns iterator to the position past the last pixel of the layer.
     */
    iterator end();

    /*
     * Returns iterator to the pixel at (x,y). The position is not checked
     * until the iterator is dereferenced.
     */
    iterator at(unsigned int x, unsigned int y);


    /* operators */

    /*
     * Assign layer from other layer. Copy all layer information including the
     * size (height and width) and the content.
     */
    cLayer& operator = (const cLayer& other);


    /*
     * cLayer::iterator
     *
     * Iterator over a 'layer' object. The value of each element is a BYTE
     * (uint8) and the iteration order is row by row, from top to bottom.
     */
    class iterator
    {
    public:
        /*
         * Copy constructor. Copy all members of the iterator.
         */
        iterator(const iterator& other);

        /*
         * Forward the iterator by one position. The iterator wraps to the next
         * line at the end of each line.
         */
        void next();

        /*
         * Set the iterator back to the previous element.
         */
        void prev();

        /*
         * Return true if the iterator points to a valid pixel of the layer
         * (that is, it is not the 'end' position).
         */
        bool hasNext();

        /*
         * Get a reference to the pixel the iterator points to. Throws
         * exception if the iterator is outside of the layer.
         */
        BYTE& operator *();

        /*
         * Compare iterator to another iterator. Test the iterator for same
         * layer and the same location inside the layer.
         */
        bool operator == (const iterator& other) const;

        /*
         * Assignment operator. Copy the iterator location.
         */
        iterator& operator = (const iterator& other);

        /*
         * Check whether an iterator is before another iterator in the layer.
         */
        bool operator < (const iterator& other) const;

        /*
         * Implement operator >, !=, >=, <=
         */
        MAKE_SIMPLE_OPERATORS(iterator);

        /*
         * Implement the two operators ++ and the two operators --.
         */
        MAKE_INCREASE_OPERATORS(iterator);

    private:
        // Every body needs some friends...
        friend class cLayer;

        /*
         * Private constructor. The instance of the iterator should be created
         * via the cLayer class.
         *
         * image - Pointer to the layer.
         * x,y   - Location inside the layer.
         */
        iterator(cLayer* image, unsigned int x, unsigned int y);


        // Members

        // The layer the iterator belongs to
        cLayer* m_image;

        // The x-axis location.
        unsigned int m_x;

        // The y-axis location.
        unsigned int m_y;
    };
    // End of class cLayer::iterator


private:
    // Members of the cLayer

    unsigned int m_width;   // Number of pixels per line
    unsigned int m_height;  // Number of lines in the layer

    // The data of the layer
    cBuffer m_data;
};

#endif // __TBA_STL_VISION_LAYER_H
